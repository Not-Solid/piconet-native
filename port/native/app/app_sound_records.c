/* app_sound_records.c: the sound's records (sound-3; fzgx-docs agent_docs/sound-2/DESIGN.md pieces 2 and 5, built in
 * agent_docs/sound-3). The game thread keeps the game's sound library, driver, ticks and CRI servers as they are; a
 * sound made anywhere else (a renderer on the device's clock) needs, per command list, what the game changed:
 *
 *   - each voice's PB words the CPU wrote since the DSP's write-back before: the AX sync (fn_800224EC) copies the
 *     voice's fields into its PB by the voice's sync flags (AXVPB +0x1C), which this file reads at the start of each
 *     AI tick, before the AX frame (fn_80021930: the sync runs first in it); fn_80022BF4 also writes some words
 *     directly (a voice dropped over the cycle budget, list 0's voices: state 0, update counts 0), which show as words
 *     whose value differs from the write-back. The mask is the union of both: a flagged write of an equal value is
 *     still a write (a voice started again on the same address), and a direct write is seen by its change;
 *   - which voices' depop words the CPU added to the next list's buses (fn_80022450: the voice's depop flag, AXVPB
 *     +0x20, set when it was stopped), so a mixer of its own can build its own bus start values (fn_80022028);
 *   - the command list's words, the aux effects' callbacks and contexts (0x801A6AC0..CC), the AI tick's time;
 *   - the writes into ARAM (ARQ, main memory to ARAM), logged in order with the list they come before, so a reader
 *     sees a stream buffer as the game had it when that list was sent, never a refill early or late.
 *
 * The check (--sound-check, a test word): a second sample-exact mixer (port/native/audio) whose PBs, depop
 * accumulators, bus start values and ARAM are its own, built from the records alone, runs each list after the game's
 * DSP and is compared with it. "records": the game's DSP is the exact mixer as ever (what is heard does not change),
 * every word the second mixer reads and writes and every sample it makes must equal the DSP's. "control": the game's
 * DSP is the control step (nax_set_control) and what is heard is the second mixer's; the words the control step makes
 * are compared with the second mixer's write-back. Totals in the run log ("sound: check: ...").
 *
 * Sources: the game's AX library in the decompilation (fn_80021930, fn_80022BF4, fn_800224EC, fn_80022450,
 * fn_80022028, fn_8002123C, fn_80020FA4, fn_80022EA4, fn_800207E8), our own callers. No emulator source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_core.h"
#include "app_rt.h"
#include "sim_arena.h"   /* sim_on_worker */
#include "sim_os.h"
#include "app_launch.h"  /* app_at_end */
#include "app_sound_records.h"
#include "app_sound_render.h"   /* the renderer's records (sound-4) */

int app_sound_check;
uint64_t app_sound_cpu_ticks(void);     /* app_sound.c */
extern __thread uint8_t *app_aram;      /* app_sound.c: the race's ARAM */

#define AX_PB_BASE 0x80164D60u          /* the PBs: 0x40 of 0xEC bytes (fn_80022EA4) */
#define AX_PB_STRIDE 0xECu
#define AX_PB_AREA (SND_VOICES * AX_PB_STRIDE)
#define AX_PB_TAIL 16u                  /* (the last PB's 244-byte map reaches 8 bytes past the area) */
#define AX_VPB_BASE (AX_PB_BASE + 0x8B00u) /* the voices (AXVPB): 0x40 of 0x224 bytes */
#define AX_VPB_STRIDE 0x224u
#define AX_LIST_HEADS 0x8015D100u       /* the 32 priority lists' heads (fn_800207E8) */
#define AX_TRIPLES 0x80164D20u          /* command 0's nine (s32 value, s16 delta) (fn_80022028) */
#define AX_TRIPLES_BYTES 54u
#define AX_BUDGET_LIMIT 0x801A6B60u     /* fn_80022BF4's cycle budget and the frame's sum */
#define AX_BUDGET_SUM 0x801A6B64u
#define AX_AUX_CB 0x801A6AC0u           /* aux A, aux B callbacks; +8: their contexts (fn_80020FA4) */
#define ARAM_BYTES 0x01000000u
#define LOG_BYTES (4u << 20)            /* the ARAM log's ring */

static inline uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static inline void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8), p[1] = (uint8_t)v; }
static inline void mask_set(uint32_t m[4], int w) { m[w >> 5] |= 1u << (w & 31); }
static inline int mask_has(const uint32_t m[4], int w) { return (int)(m[w >> 5] >> (w & 31) & 1u); }
static void mask_range(uint32_t m[4], int from, int to)
{
    for (int w = from; w <= to; w++)
        mask_set(m, w);
}

/* The PB words the sync copies from the voice into its PB for a set of sync flags (fn_800224EC, by its byte offsets).
 * With no flag it copies nothing that way (it reads the state, the envelope and the address back). */
static void sync_mask(uint32_t f, uint32_t m[4])
{
    if (!f)
        return;
    if (f & 0x80000000u) {
        mask_range(m, 0, SND_PB_WORDS - 1);
        return;
    }
    if (f & 0x1)
        mask_range(m, 4, 5);
    if (f & 0x2)
        mask_set(m, 6);
    if (f & 0x4)
        mask_set(m, 7);
    if (f & 0x8)
        mask_set(m, 8);
    if (f & 0x10)
        mask_range(m, 9, 26);
    if (f & 0x40)
        mask_range(m, 32, 33);
    else if (f & 0x20)
        mask_range(m, 27, 33);
    if (f & 0x80)
        mask_range(m, 34, 38);
    if (f & 0x100)
        mask_range(m, 41, 49);
    if (f & 0x400)
        mask_set(m, 51);
    else if (f & 0x200)
        mask_range(m, 50, 51);
    if (f & 0x800)
        mask_range(m, 52, 54);
    if (f & 0x1E000) {
        if (f & 0x2000)
            mask_set(m, 55);
        if (f & 0x4000)
            mask_range(m, 57, 58);
        if (f & 0x8000)
            mask_range(m, 59, 60);
        if (f & 0x10000)
            mask_range(m, 61, 62);
    } else if (f & 0x1000)
        mask_range(m, 55, 62);
    if (f & 0x20000)
        mask_range(m, 63, 82);
    if (f & 0x80000)
        mask_range(m, 83, 84);
    else if (f & 0x40000)
        mask_range(m, 83, 89);
    if (f & 0x100000)
        mask_range(m, 90, 92);
}

void snd_sync_mask(uint32_t f, uint32_t m[4]) { sync_mask(f, m); }

/* ---- the race's records state (per race: a race switch keeps each race's own) ---- */
typedef struct aram_log
{
    uint8_t *buf;
    uint64_t wr, rd;   /* byte positions (the producer writes wr, the reader rd) */
    uint64_t lost;     /* entries the full ring dropped: the reader takes the whole ARAM again */
} aram_log;

typedef struct rec_state
{
    uint32_t flags[SND_VOICES];
    uint8_t depop[SND_VOICES];
    int snapped;              /* a tick's snapshot waits for its list */
    uint8_t p[AX_PB_AREA];    /* the PBs as the DSP reads this list */
    uint8_t w[AX_PB_AREA];    /* the DSP's write-back of the list before */
    int have_w;
    uint64_t lists;
    snd_record rec;
    int have_rec;
    aram_log log;
} rec_state;
static SIM_INST rec_state *s_rs;

/* The check's mixer: the exact mixer over PBs, depop accumulators, bus start values and ARAM of its own. */
typedef struct priv_buf
{
    uint32_t addr, len;
    int keep;                 /* the surround buffer: kept from list to list (command 7 reads the one before) */
    uint8_t bytes[0x780];
} priv_buf;
typedef struct shadow
{
    nax_mixer *mix;
    uint8_t pb[AX_PB_AREA + AX_PB_TAIL];
    uint8_t *aram;
    int32_t acc[9];
    uint8_t tri[AX_TRIPLES_BYTES];
    priv_buf priv[8];
    int npriv;
    uint64_t lost_seen;       /* the log's drops it has taken the whole ARAM again for */
} shadow;
static SIM_INST shadow *s_sh;

/* the check's totals (the process's) */
static struct {
    uint64_t lists, exact, in_lists, in_words, tri_lists, wb_lists, wb_words, out_lists, buf_lists;
    uint64_t changes, flagged_words, changed_words, equal_flagged, depop_events, budget_frames;
    uint64_t log_entries, log_bytes, log_live, log_lost;
    int said;
} s_ck;

/* the records are made for --sound-check and for the renderer (app_sound_render.c) */
static int rec_on(void) { return (app_sound_check || snd_rnd_records()) && !sim_on_worker; }

static rec_state *rs(void)
{
    if (!s_rs) {
        s_rs = (rec_state *)calloc(1, sizeof *s_rs);
        if (!s_rs)
            app_fail("sound: no memory for the sound's records");
        if (app_sound_check) {   /* (the check's own log; the renderer's is its link's) */
            s_rs->log.buf = (uint8_t *)malloc(LOG_BYTES);
            if (!s_rs->log.buf)
                app_fail("sound: no memory for the ARAM log");
        }
    }
    return s_rs;
}

/* ---- the snapshot: each voice in the priority lists (fn_800207E8: 0..31), its sync flags (+0x1C, synced in lists
 * 31..1 only, fn_80022BF4) and its depop flag (+0x20, taken in every list) ---- */
void snd_rec_tick(void)
{
    if (!rec_on())
        return;
    rec_state *s = rs();
    memset(s->flags, 0, sizeof s->flags);
    memset(s->depop, 0, sizeof s->depop);
    for (uint32_t l = 0; l < 32; l++) {
        uint32_t node = app_r32(AX_LIST_HEADS + 4u * l);
        for (int n = 0; node && n < SND_VOICES; n++, node = app_r32(node)) {
            if (node < AX_VPB_BASE || node >= AX_VPB_BASE + SND_VOICES * AX_VPB_STRIDE)
                break;
            const uint32_t v = app_r32(node + 0x18);
            if (v >= SND_VOICES)
                continue;
            if (l)
                s->flags[v] = app_r32(node + 0x1C);
            s->depop[v] = app_r32(node + 0x20) != 0;
        }
    }
    s->snapped = 1;
}

/* ---- the ARAM log: entries (u32 ARAM offset, u32 length, u32 kind, u32 0) then the bytes, 16-byte aligned, in a
 * ring. Kind 1: the bytes follow; 2: too long for the ring or no room: the reader copies them from the race's ARAM
 * (exact while the reader follows at once, as the check does; counted). A full ring drops the entry (counted: the
 * reader must take the whole ARAM again). ---- */
void snd_rec_aram(const uint8_t *aram, uint32_t dst, uint32_t len)
{
    if (!rec_on() || !len)
        return;
    snd_rnd_aram(aram, dst, len);   /* (the renderer's view of ARAM) */
    if (!app_sound_check || !rs()->log.buf)
        return;
    aram_log *g = &rs()->log;
    const uint64_t room = LOG_BYTES - (g->wr - __atomic_load_n(&g->rd, __ATOMIC_ACQUIRE));
    uint64_t need = 16u + (((uint64_t)len + 15u) & ~15ull);
    uint32_t kind = 1;
    if (len > LOG_BYTES / 4 || need > room)
        kind = 2, need = 16;
    if (need > room) {
        s_ck.log_lost++;
        __atomic_add_fetch(&g->lost, 1, __ATOMIC_RELEASE);
        return;
    }
    uint32_t head[4] = {dst, len, kind, 0};
    memcpy(g->buf + g->wr % LOG_BYTES, head, 16);
    if (kind == 1) {
        const uint64_t at = (g->wr + 16) % LOG_BYTES, first = LOG_BYTES - at < len ? LOG_BYTES - at : len;
        memcpy(g->buf + at, aram + dst, first);
        if (first < len)
            memcpy(g->buf, aram + dst + first, len - first);
        s_ck.log_bytes += len;
    } else
        s_ck.log_live++;
    s_ck.log_entries++;
    __atomic_store_n(&g->wr, g->wr + need, __ATOMIC_RELEASE);
}

/* (the reader) the log's entries up to `to` into `view` */
static void log_apply(aram_log *g, uint8_t *view, uint64_t to)
{
    uint64_t rd = g->rd;
    while (rd < to) {
        uint32_t head[4];
        memcpy(head, g->buf + rd % LOG_BYTES, 16);
        const uint32_t dst = head[0] & (ARAM_BYTES - 1), len = head[1];
        const uint32_t n = dst + len > ARAM_BYTES ? ARAM_BYTES - dst : len;
        if (head[2] == 1) {
            const uint64_t at = (rd + 16) % LOG_BYTES, first = LOG_BYTES - at < n ? LOG_BYTES - at : n;
            memcpy(view + dst, g->buf + at, first);
            if (first < n)
                memcpy(view + dst + first, g->buf, n - first);
            rd += 16u + (((uint64_t)len + 15u) & ~15ull);
        } else {
            if (app_aram)
                memcpy(view + dst, app_aram + dst, n);
            rd += 16u;
        }
    }
    __atomic_store_n(&g->rd, rd, __ATOMIC_RELEASE);
}

/* ---- the record of one list ---- */
void snd_rec_before(uint32_t list_addr, uint32_t words)
{
    if (!rec_on())
        return;
    rec_state *s = rs();
    memcpy(s->p, app_g(AX_PB_BASE), AX_PB_AREA);
    snd_record *r = &s->rec;
    r->number = s->lists++;
    r->ai_ticks = app_sound_cpu_ticks();
    r->list_addr = list_addr;
    r->list_words = (uint16_t)(words < SND_LIST_WORDS ? words : SND_LIST_WORDS);
    for (uint32_t i = 0; i < r->list_words; i++)
        r->list[i] = sim_arena_has(list_addr + 2u * i, 2) ? app_r16(list_addr + 2u * i) : 0;
    for (int k = 0; k < 2; k++)
        r->aux_cb[k] = app_r32(AX_AUX_CB + 4u * (uint32_t)k), r->aux_ctx[k] = app_r32(AX_AUX_CB + 8u + 4u * (uint32_t)k);
    r->aram_log = s->log.wr;
    r->budget_over = app_r32(AX_BUDGET_SUM) >= app_r32(AX_BUDGET_LIMIT);
    s_ck.budget_frames += r->budget_over;
    r->n = 0;
    for (int v = 0; v < SND_VOICES; v++) {
        snd_voice_change *c = &r->v[r->n];
        memset(c->mask, 0, sizeof c->mask);
        const uint8_t *p = s->p + AX_PB_STRIDE * (uint32_t)v, *w = s->w + AX_PB_STRIDE * (uint32_t)v;
        if (!s->have_w)
            mask_range(c->mask, 0, SND_PB_WORDS - 1);   /* (the first list: the whole PB) */
        else if (s->snapped)
            sync_mask(s->flags[v], c->mask);
        int flagged = 0, changed = 0;
        for (int k = 0; k < SND_PB_WORDS; k++) {
            const int differs = s->have_w && be16(p + 2 * k) != be16(w + 2 * k);
            const int by_flag = mask_has(c->mask, k);
            flagged += by_flag, changed += differs;
            s_ck.equal_flagged += by_flag && !differs && s->have_w;
            if (differs && !by_flag)
                mask_set(c->mask, k);
        }
        const int depop = s->snapped && s->depop[v];
        if (!(c->mask[0] | c->mask[1] | c->mask[2] | c->mask[3]) && !depop)
            continue;
        c->voice = (uint8_t)v, c->depop = (uint8_t)depop, c->flagged = (uint16_t)flagged;
        for (int k = 0; k < SND_PB_WORDS; k++)
            c->pb[k] = be16(p + 2 * k);
        s_ck.changes++, s_ck.flagged_words += (uint64_t)flagged, s_ck.changed_words += (uint64_t)changed;
        s_ck.depop_events += (uint64_t)depop;
        r->n++;
    }
    snd_rnd_stage(r, s->p, s->snapped ? s->flags : NULL);   /* (the renderer's record of this list) */
    s->snapped = 0;
    s->have_rec = 1;
}

const snd_record *snd_rec_last(void) { return s_rs && s_rs->have_rec ? &s_rs->rec : NULL; }

/* ---- the check's mixer ---- */
static uint8_t *shadow_map(void *user, uint32_t addr, uint32_t size)
{
    shadow *h = (shadow *)user;
    if (addr >= AX_PB_BASE && (uint64_t)addr + size <= (uint64_t)AX_PB_BASE + AX_PB_AREA + AX_PB_TAIL)
        return h->pb + (addr - AX_PB_BASE);
    if (addr == AX_TRIPLES && size <= AX_TRIPLES_BYTES)
        return h->tri;
    for (int i = 0; i < h->npriv; i++)
        if (addr >= h->priv[i].addr && (uint64_t)addr + size <= (uint64_t)h->priv[i].addr + h->priv[i].len)
            return h->priv[i].bytes + (addr - h->priv[i].addr);
    return sim_arena_has(addr, size) ? app_g(addr) : NULL;
}

static shadow *sh(nax_voice_gain gain)
{
    if (s_sh)
        return s_sh;
    s_sh = (shadow *)calloc(1, sizeof *s_sh);
    if (!s_sh || !(s_sh->aram = (uint8_t *)sim_os_pages(ARAM_BYTES)))
        app_fail("sound: --sound-check: no memory for the check's mixer");
    nax_config c;
    memset(&c, 0, sizeof c);
    c.bus.user = s_sh;
    c.bus.map = shadow_map;
    c.aram = s_sh->aram;
    c.aram_size = ARAM_BYTES;
    c.voice_gain = gain;
    if (!(s_sh->mix = nax_create(&c)))
        app_fail("sound: --sound-check: the check's mixer did not start");
    return s_sh;
}

/* A buffer this list writes for the CPU (aux sends, the output; the surround buffer kept): the check's own in
 * "records" (the DSP's are the game's), the game's in "control" (the check's mixer is the sound) but for the
 * surround buffer, which only the mixers read. */
static void priv_add(shadow *h, uint32_t addr, uint32_t len, int keep)
{
    addr = (addr & 0x7FFFFFFFu) | 0x80000000u;
    for (int i = 0; i < h->npriv; i++)
        if (h->priv[i].addr == addr)
            return;
    if (h->npriv == 8)
        return;
    priv_buf *b = &h->priv[h->npriv++];
    b->addr = addr, b->len = len, b->keep = keep;
    memset(b->bytes, 0, sizeof b->bytes);
}

static void priv_for_list(shadow *h, const snd_record *r)
{
    int kept = 0;
    for (int i = 0; i < h->npriv; i++)   /* (only the surround buffer stays from the list before) */
        if (h->priv[i].keep)
            h->priv[kept++] = h->priv[i];
    h->npriv = kept;
    static const uint8_t args[20] = {2, 5, 2, 0, 4, 4, 2, 2, 4, 2, 0, 0, 0, 3, 4, 0, 4, 2, 4, 12};
    for (int k = 0; k < r->list_words;) {
        const uint16_t c = r->list[k];
        if (c > 19 || c == 15 || k + 1 + args[c] > r->list_words)
            break;
        const uint16_t *a = r->list + k + 1;
        if ((c == 4 || c == 5) && app_sound_check == 1)
            priv_add(h, (uint32_t)a[0] << 16 | a[1], 0x780, 0);
        if (c == 14) {
            priv_add(h, (uint32_t)a[0] << 16 | a[1], 0x280, 1);
            if (app_sound_check == 1)
                priv_add(h, (uint32_t)a[2] << 16 | a[3], 0x280, 0);
        }
        k += 1 + args[c];
    }
}

/* the depop words (41-49) into the bus accumulators (fn_80022450: aL, aAuxAL, aAuxBL, aR, aAuxAR, aAuxBR, aS, aAuxAS,
 * aAuxBS to main L, aux A L, aux B L, main R, ...), and the accumulators into command 0's triples (fn_80022028) */
static const int k_acc_of_word[9] = {0, 3, 6, 1, 4, 7, 2, 5, 8};
static void shadow_triples(shadow *h)
{
    for (int k = 0; k < 9; k++) {
        int32_t v = h->acc[k] / 160;
        uint8_t *t = h->tri + 6 * k;
        if (v) {
            v = v > 20 ? 20 : v < -20 ? -20 : v;
            const uint32_t value = (uint32_t)h->acc[k];
            t[0] = (uint8_t)(value >> 24), t[1] = (uint8_t)(value >> 16), t[2] = (uint8_t)(value >> 8), t[3] = (uint8_t)value;
            put16(t + 4, (uint16_t)(int16_t)-v);
            h->acc[k] -= v * 160;
        } else {
            h->acc[k] = 0;
            memset(t, 0, 6);
        }
    }
}

static void say_first(const char *what, uint64_t list, int voice, int word, unsigned mine, unsigned game)
{
    if (s_ck.said >= 12)
        return;
    s_ck.said++;
    app_say("sound: check: list %llu: %s differs (voice %d, word %d: the records' mixer %04X, the game's %04X)",
            (unsigned long long)list, what, voice, word, mine, game);
}

static void check_say(void)
{
    app_say("sound: check (%s): lists %llu, exact %llu; inputs differing %llu lists (%llu words), triples %llu, "
            "write-back %llu lists (%llu words), output %llu, buffers %llu; changes %llu (words by flag %llu, of them "
            "equal values %llu; changed values %llu), depop events %llu, budget frames %llu; ARAM log %llu entries, "
            "%.1f MB, %llu read live, %llu lost",
            app_sound_check == 1 ? "records" : "control", (unsigned long long)s_ck.lists, (unsigned long long)s_ck.exact,
            (unsigned long long)s_ck.in_lists, (unsigned long long)s_ck.in_words, (unsigned long long)s_ck.tri_lists,
            (unsigned long long)s_ck.wb_lists, (unsigned long long)s_ck.wb_words, (unsigned long long)s_ck.out_lists,
            (unsigned long long)s_ck.buf_lists, (unsigned long long)s_ck.changes, (unsigned long long)s_ck.flagged_words,
            (unsigned long long)s_ck.equal_flagged, (unsigned long long)s_ck.changed_words,
            (unsigned long long)s_ck.depop_events, (unsigned long long)s_ck.budget_frames,
            (unsigned long long)s_ck.log_entries, (double)s_ck.log_bytes / 1e6, (unsigned long long)s_ck.log_live,
            (unsigned long long)s_ck.log_lost);
}

/* the words the control step does not make (nax.h): not compared in "control" */
static int not_made(int w) { return (w >= 41 && w <= 49) || w == 81 || w == 82 || (w >= 86 && w <= 89); }

void snd_rec_after(nax_mixer *dsp, nax_voice_gain gain)
{
    if (!rec_on())
        return;
    rec_state *s = rs();
    memcpy(s->w, app_g(AX_PB_BASE), AX_PB_AREA);
    s->have_w = 1;
    if (!s->have_rec || !app_sound_check)
        return;
    static int at_end;
    if (!at_end++)
        app_at_end(check_say);
    shadow *h = sh(gain);
    const snd_record *r = &s->rec;
    /* the records into the check's mixer: the ARAM writes before this list, the depop words of the voices the CPU
     * stopped (before their writes), the words the CPU wrote, the bus start values */
    const uint64_t lost = __atomic_load_n(&s->log.lost, __ATOMIC_ACQUIRE);
    if (lost != h->lost_seen && app_aram) {
        /* (entries dropped: the whole ARAM as it is now, the log's older entries passed over) */
        memcpy(h->aram, app_aram, ARAM_BYTES);
        __atomic_store_n(&s->log.rd, s->log.wr, __ATOMIC_RELEASE);
        h->lost_seen = lost;
    } else
        log_apply(&s->log, h->aram, r->aram_log);
    for (int i = 0; i < r->n; i++)
        if (r->v[i].depop) {
            const uint8_t *q = h->pb + AX_PB_STRIDE * r->v[i].voice;
            for (int k = 0; k < 9; k++)
                h->acc[k_acc_of_word[k]] += (int16_t)be16(q + 2 * (41 + k));
        }
    for (int i = 0; i < r->n; i++) {
        const snd_voice_change *c = &r->v[i];
        uint8_t *q = h->pb + AX_PB_STRIDE * c->voice;
        for (int k = 0; k < SND_PB_WORDS; k++)
            if (mask_has(c->mask, k))
                put16(q + 2 * k, c->pb[k]);
    }
    shadow_triples(h);
    int in_words = 0, tri = 0, wb_words = 0, out = 0, bufs = 0;
    if (app_sound_check == 1) {
        for (uint32_t x = 0; x < AX_PB_AREA; x += 2) {
            if ((x % AX_PB_STRIDE) / 2 >= SND_PB_WORDS || be16(h->pb + x) == be16(s->p + x))
                continue;
            if (!in_words)
                say_first("an input word", r->number, (int)(x / AX_PB_STRIDE), (int)(x % AX_PB_STRIDE / 2),
                          be16(h->pb + x), be16(s->p + x));
            in_words++;
        }
        tri = memcmp(h->tri, app_g(AX_TRIPLES), AX_TRIPLES_BYTES) != 0;
        if (tri)
            say_first("command 0's triples", r->number, -1, -1, be16(h->tri), be16(app_g(AX_TRIPLES)));
    }
    priv_for_list(h, r);
    nax_run_words(h->mix, r->list, r->list_words);
    for (uint32_t x = 0; x < AX_PB_AREA; x += 2) {
        const int w = (int)(x % AX_PB_STRIDE / 2);
        if (w >= SND_PB_WORDS || (app_sound_check == 2 && not_made(w)) || be16(h->pb + x) == be16(s->w + x))
            continue;
        if (!wb_words)
            say_first("a written-back word", r->number, (int)(x / AX_PB_STRIDE), w, be16(h->pb + x), be16(s->w + x));
        wb_words++;
    }
    if (app_sound_check == 1) {
        out = memcmp(nax_output(h->mix), nax_output(dsp), NAX_FRAME_SAMPLES * 4) != 0;
        if (out)
            say_first("the output frame", r->number, -1, -1, 0, 0);
        for (int i = 0; i < h->npriv; i++)
            if (sim_arena_has(h->priv[i].addr, h->priv[i].len) &&
                memcmp(h->priv[i].bytes, app_g(h->priv[i].addr), h->priv[i].len)) {
                if (!bufs)
                    say_first("a buffer for the CPU", r->number, -1, (int)(h->priv[i].addr & 0xFFFF), 0, 0);
                bufs++;
            }
    }
    s_ck.lists++;
    s_ck.in_lists += in_words != 0, s_ck.in_words += (uint64_t)in_words, s_ck.tri_lists += tri;
    s_ck.wb_lists += wb_words != 0, s_ck.wb_words += (uint64_t)wb_words, s_ck.out_lists += out, s_ck.buf_lists += bufs != 0;
    s_ck.exact += !in_words && !tri && !wb_words && !out && !bufs;
    if (s_ck.lists % 2000 == 0)
        check_say();
}

const int16_t *snd_rec_output(void)
{
    return app_sound_check == 2 && !sim_on_worker && s_sh && s_rs && s_rs->have_rec ? nax_output(s_sh->mix) : NULL;
}

void snd_rec_race_free(void)
{
    snd_rnd_race_free();
    if (s_sh) {
        nax_destroy(s_sh->mix);
        sim_os_pages_free(s_sh->aram, ARAM_BYTES);
        free(s_sh);
        s_sh = NULL;
    }
    if (s_rs) {
        free(s_rs->log.buf);
        free(s_rs);
        s_rs = NULL;
    }
}
