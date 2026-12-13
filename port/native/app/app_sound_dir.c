/* app_sound_dir.c: where each of the game's voices comes from (surround-1, 2026-12-06; the trace: fzgx-docs
 * agent_docs/sound-surround/STATE.md "Item 1"). The game places a sound from its camera (the listener pass
 * fn_1_A3D5C, the one-shot pass fn_1_A5594: yaw and pitch in view space, fn_8006EF10) and keeps only a stereo pan:
 * a sound behind is mirrored to the front. This file keeps the full direction and joins it to the AX voice:
 *
 *   - Engines: the engine pass fn_1_739C sends a machine's engine on the sound driver's track = its slot (0..3) of
 *     the slot table (.bss 0x6F1E4, 20 bytes a slot, +1 the machine); the driver writes each voice's track at its
 *     start (fn_80060C54). So: AX voice -> driver voice (its AXVPB at +0x2C) -> track -> slot -> machine -> the
 *     direction the listener pass found for that machine (kept here by its site row).
 *   - Placed one-shots: they take the effect channel's pan (port 1, group 15: controller 0x2A, fn_80067344(1, 16,
 *     0xB02A0000, pan)) at their notes' start (fn_8005DCEC: a note pan byte with 0x80). Every 0x2A carries the
 *     direction its sender had (the listener pass's machine, fn_1_A3BD8's slot, fn_1_A5594's position); a one-shot
 *     (0xA8..0xAC, fn_80067898) queued while that sender's scope is open carries it on (rows in the driver's frame
 *     fn_80067974 follow it through the queues to the notes it starts, by the out-queue's index) to its voices.
 *     A one-shot queued outside such a scope (the console plays it at whatever pan the last 0x2A left, another
 *     machine's: fn_1_A31E4's boost) is placeless here: front pair, the console's pan (counted: "at another's pan").
 *   - Everything else is placeless: music, menus, notes with their own pan, tracks 4..7 (the followed machine's
 *     layers and ride loops, centred on the console), every voice while more than one view is drawn.
 *
 * The site rows (app-sites.tsv, "surround") only call in here; this file writes only its own state (SIM_INST: per
 * race and per thread, so a worker's or a lane's run touches its own copy, never read) and reads the game's memory
 * at the list. Nothing here is read by the race.
 * Sources: the decompilation (CC0) at the generator's pin: fn_80063094, fn_80067344, fn_80067898, fn_80067974,
 * fn_8005FDE0, fn_80062654, fn_80060C54, fn_8005DCEC, fn_8006953C, fn_80068EB4, fn_80065A7C, fn_800643F4; sound.c
 * fn_1_A3D5C, fn_1_A5594, fn_1_A3BD8, fn_1_A31E4; camera.c fn_1_727C, fn_1_739C. No emulator source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_core.h"
#include "app_mirror.h"
#include "app_rt.h"
#include "sim_arena.h"   /* sim_on_worker */
#include "sim_image.h"   /* SIM_BSS */
#include "sim_lanes.h"   /* sim_on_lane */
#include "sim_mem.h"     /* SIM_A */
#include "app_sound_dir.h"

#define DRV_STATE 0x801A6C80u      /* the sound driver's state (a pointer; fn_80068BFC) */
#define DRV_VOICES 0x1408u         /* its voices: 64 of 0x118 (+0 state, +2 channel entry, +6 track, +0x2C AXVPB) */
#define DRV_VOICE_SIZE 0x118u
#define AX_VPB_BASE (0x80164D60u + 0x8B00u) /* the AX voices (app_sound_records.c): 0x40 of 0x224 */
#define AX_VPB_STRIDE 0x224u
#define SLOTS 0x6F1E4u             /* .bss: the engine pass's slot table, 20 bytes a slot */
#define SLOT_SIZE 20u
#define VIEWS 0xF68u               /* .bss: a pointer to the camera state (+0 flags, +0x48 kind, +0x49 views) */
#define FRESH_LISTS 16u            /* a machine's direction older than this (80 ms) is not used */

typedef struct dir_t
{
    int16_t az, el;  /* 1/65536 of a turn: az 0 ahead, + right, +-0x8000 behind; el the game's pitch (+ up) */
    float dist;
    uint8_t ok;      /* 1: a direction */
    uint8_t pan;     /* (a pushed 0x2A's) its pan byte, (val >> 8) & 0x7F */
    uint16_t src;    /* the sound source (surround-2): 1 + the machine's index, or 0x100 + a serial for a place of the
                      * one-shot pass (fn_1_A5594: a position of its own) */
} dir_t;

typedef struct dir_state
{
    uint32_t lists;           /* records made (the stamps' clock) */
    dir_t mach[64];           /* per machine, from the listener pass */
    uint32_t stamp[64];
    dir_t next;               /* what the next 0x2A carries */
    dir_t pushed;             /* the last 0x2A queued */
    int scope;                /* its sender's one-shots still to come (a 0x2A queued with a direction) */
    struct { uint32_t msg; dir_t d; } q[64]; /* one-shots queued, in the queue's order */
    int q_rd, q_n;
    dir_t cur;                /* (the driver's frame) the one-shot being started */
    int w0;                   /* the out-queue's write index before it */
    dir_t out[64];            /* by the out-queue's index: what its start notes carry */
    dir_t note;               /* (dispatch) the message being dispatched carries */
    dir_t voice[64];          /* per driver voice: its one-shot's direction at its start */
    /* counts */
    uint64_t q_placed, q_other, q_none, q_mismatch, voice_placed, voice_panmismatch;
    uint64_t lists_placed_engine, lists_placed_oneshot, lists_views, voices_seen;
    int views_said;
    uint32_t point_serial;    /* (fn_1_A5594's places: each its own source) */
    /* (the last list's placed voices, for snd_dir_say) */
    int last_n;
    struct { uint8_t voice, kind; int16_t az; float dist; } last[8];
} dir_state;

static SIM_INST dir_state s_d;

static int off_thread(void) { return sim_on_worker || sim_on_lane(); }

static dir_t dir_make(int pitch, int yaw, float d2, uint16_t src)
{
    dir_t d;
    d.az = (int16_t)(-(int32_t)(int16_t)yaw); /* (the game's pan is -yaw: right positive) */
    d.el = (int16_t)pitch;                    /* (fn_8006EF10: atan2 of the view's up over the level distance) */
    d.dist = d2 > 0.0f ? sqrtf(d2) : 0.0f;
    d.ok = 1, d.pan = 0;
    d.src = src;
    return d;
}

/* ---- the site rows (app-sites.tsv) ---- */
/* fn_1_A3D5C's end: machine `obj`'s direction (its pitch and yaw in view space, squared distance) */
void app_snd_dir_listener(const void *obj, int pitch, int yaw, float d2)
{
    if (off_thread())
        return;
    const uint32_t m = (uint32_t)SIM_A(obj) & 63u;
    s_d.mach[m] = dir_make(pitch, yaw, d2, (uint16_t)(1u + m));
    s_d.stamp[m] = s_d.lists;
    s_d.next = s_d.mach[m];
    s_d.scope = 0;
}
/* fn_1_A3D5C's far way out (out of hearing, or a silent ghost) */
void app_snd_dir_listener_far(const void *obj)
{
    if (off_thread())
        return;
    const uint32_t m = (uint32_t)SIM_A(obj) & 63u;
    memset(&s_d.mach[m], 0, sizeof s_d.mach[m]);
    memset(&s_d.next, 0, sizeof s_d.next);
    s_d.scope = 0;
}
/* fn_1_A3BD8 before its 0x2A: slot `index`'s machine */
void app_snd_dir_slot(int index)
{
    if (off_thread())
        return;
    memset(&s_d.next, 0, sizeof s_d.next);
    s_d.scope = 0;
    if (index < 0 || index > 5)
        return;
    const uint32_t m = *app_g(SIM_BSS(SLOTS) + SLOT_SIZE * (uint32_t)index + 1u);
    if (m < 64 && s_d.mach[m].ok && s_d.lists - s_d.stamp[m] <= FRESH_LISTS)
        s_d.next = s_d.mach[m];
}
/* fn_1_A5594 before its 0x2A: the position's own direction */
void app_snd_dir_point(int pitch, int yaw, float d2)
{
    if (off_thread())
        return;
    s_d.next = dir_make(pitch, yaw, d2, (uint16_t)(0x100u + (s_d.point_serial++ & 0xFFu)));
    s_d.scope = 0;
}
/* fn_1_A5594 before its pan back to the centre */
void app_snd_dir_none(void)
{
    if (off_thread())
        return;
    memset(&s_d.next, 0, sizeof s_d.next);
    s_d.scope = 0;
}
/* the end of a sender's one-shots (fn_1_A3BD8's end, fn_1_739C's end) */
void app_snd_dir_close(void)
{
    if (off_thread())
        return;
    s_d.scope = 0;
}
/* fn_80067344 after a message went into the driver's in-queue */
void app_snd_dir_b_queued(uint32_t val)
{
    if (off_thread())
        return;
    if ((val & 0xFF7F00FFu) != 0xBF2A0001u) /* (the effect channel's pan: port 1, group 15, controller 0x2A) */
        return;
    s_d.pushed = s_d.next;
    s_d.pushed.pan = (uint8_t)((val >> 8) & 0x7F);
    s_d.scope = s_d.next.ok;
    memset(&s_d.next, 0, sizeof s_d.next);
}
/* fn_80067898 after a message went into the driver's in-queue */
void app_snd_dir_a_queued(uint32_t val)
{
    if (off_thread())
        return;
    const uint32_t top = val >> 24;
    if (top < 0xA8u || top >= 0xADu)
        return;
    dir_t d;
    memset(&d, 0, sizeof d);
    if (s_d.scope)
        d = s_d.pushed, s_d.q_placed++;
    else if (s_d.pushed.ok)
        s_d.q_other++; /* (the console plays it at another sender's pan: placeless here) */
    else
        s_d.q_none++;
    if (s_d.q_n == 64) /* (the queue holds 64: an old one is gone) */
        s_d.q_rd = (s_d.q_rd + 1) & 63, s_d.q_n--;
    s_d.q[(s_d.q_rd + s_d.q_n) & 63].msg = val;
    s_d.q[(s_d.q_rd + s_d.q_n) & 63].d = d;
    s_d.q_n++;
}
/* fn_80067974: a one-shot taken from the in-queue (fn_8006953C starts it; its first notes go into the out-queue) */
void app_snd_dir_start_begin(uint32_t msg, uint32_t out_write)
{
    memset(&s_d.cur, 0, sizeof s_d.cur);
    s_d.w0 = (int)(out_write & 63u);
    while (s_d.q_n > 0) { /* (the head is this one; one the in-queue lost is passed over) */
        const int h = s_d.q_rd;
        s_d.q_rd = (s_d.q_rd + 1) & 63, s_d.q_n--;
        if (s_d.q[h].msg == msg) {
            s_d.cur = s_d.q[h].d;
            return;
        }
        s_d.q_mismatch++;
    }
}
void app_snd_dir_start_end(uint32_t out_write)
{
    for (int i = s_d.w0; i != (int)(out_write & 63u); i = (i + 1) & 63)
        s_d.out[i] = s_d.cur;
    memset(&s_d.cur, 0, sizeof s_d.cur);
}
/* fn_80067974: the out-queue's message at `index` dispatched now (fn_8005FDE0) */
void app_snd_dir_dispatch(uint32_t msg, uint32_t index)
{
    (void)msg;
    s_d.note = s_d.out[index & 63u];
    memset(&s_d.out[index & 63u], 0, sizeof s_d.out[0]);
}
/* fn_8005DCEC: driver voice `voice` started by the note being dispatched; `note_pan` its pan byte (0x80: the
 * channel's), `chan_pan` the channel entry's pan now */
void app_snd_dir_voice(int voice, unsigned note_pan, unsigned chan_pan)
{
    if (voice < 0 || voice > 63)
        return;
    dir_t d;
    memset(&d, 0, sizeof d);
    if (s_d.note.ok && (note_pan & 0x80u)) {
        if ((chan_pan & 0x7Fu) == s_d.note.pan)
            d = s_d.note, s_d.voice_placed++;
        else
            s_d.voice_panmismatch++;
    }
    s_d.voice[voice] = d;
}

/* ---- at each list ---- */
static int views_now(void)
{
    const uint32_t st = app_r32(SIM_BSS(VIEWS));
    if (!st)
        return 0;
    const uint8_t kind = *app_g(st + 0x48);
    if (kind == 11 || (app_r32(st) & 0x80000000u))
        return 1;
    return *app_g(st + 0x49);
}

/* MIRROR MODE (app_mirror.h): a placed voice heard from the mirrored side. Its direction across negated (spatial audio), and on the
 * main pair its left and right swapped as the renderer reads them: the PB's mixer pairs (nax.h NAX_PB_MIXER: main L, R; aux A L,
 * R; aux B L, R: (volume, delta) words 9-20), their enable bits in the mixer control (word 6: 0x1 0x2, 0x10 0x20, 0x200 0x400) and
 * the words' written bits (mask). The record's own copy only: the game's PBs and the console's mix are not touched. */
static void swap16(uint16_t *a, uint16_t *b) { const uint16_t t = *a; *a = *b, *b = t; }
static void swap_bits16(uint16_t *w, uint16_t x, uint16_t y)
{
    const int hx = (*w & x) != 0, hy = (*w & y) != 0;
    *w = (uint16_t)((*w & (uint16_t)~(x | y)) | (hx ? y : 0u) | (hy ? x : 0u));
}
static void swap_mask(uint32_t mask[4], int a, int b)
{
    const int ha = (mask[a >> 5] >> (a & 31)) & 1, hb = (mask[b >> 5] >> (b & 31)) & 1;
    mask[a >> 5] = (mask[a >> 5] & ~(1u << (a & 31))) | ((uint32_t)hb << (a & 31));
    mask[b >> 5] = (mask[b >> 5] & ~(1u << (b & 31))) | ((uint32_t)ha << (b & 31));
}
static void mirror_pair(nax_rnd_voice_in *e)
{
    static const int pairs[3][2] = {{9, 11}, {13, 15}, {17, 19}};   /* the left (volume, delta) and its right's */
    for (int p = 0; p < 3; p++)
        for (int k = 0; k < 2; k++) {
            swap16(&e->pb[pairs[p][0] + k], &e->pb[pairs[p][1] + k]);
            swap_mask(e->mask, pairs[p][0] + k, pairs[p][1] + k);
        }
    swap_bits16(&e->pb[6], 0x0001u, 0x0002u);
    swap_bits16(&e->pb[6], 0x0010u, 0x0020u);
    swap_bits16(&e->pb[6], 0x0200u, 0x0400u);
}
static void mirror_voice(nax_rnd_voice_in *e)
{
    e->az = (int16_t)(e->az == INT16_MIN ? INT16_MIN : -e->az);   /* (+-0x8000, straight behind, is its own mirror) */
    mirror_pair(e);
}

void snd_dir_fill(nax_rnd_list *l)
{
    s_d.lists++;
    for (int i = 0; i < l->n; i++) {
        nax_rnd_voice_in *e = &l->v[i];
        e->placed = 0, e->az = e->el = 0, e->dist = 0.0f, e->src = 0, e->block = 0;
    }
    const uint32_t st = app_r32(DRV_STATE);
    if (!st)
        return;
    const int views = views_now();
    const int mirrored = app_mirror_on();
    if (views > 1) {
        s_d.lists_views++;
        if (!s_d.views_said) {
            s_d.views_said = 1;
            app_say("sound: spatial audio: %d views are drawn: the game mixes them into one stereo, so every voice stays "
                    "placeless (plain stereo on the front pair) while they are%s", views,
                    mirrored ? "; Mirror mode: each placed voice's left and right swapped" : "");
        }
        if (!mirrored)
            return;   /* (mirrored: the placed voices found below have their left and right swapped, and stay placeless) */
    } else
        s_d.views_said = 0;
    int8_t drv[64]; /* AX voice -> driver voice */
    memset(drv, -1, sizeof drv);
    for (int d = 0; d < 64; d++) {
        const uint32_t v = st + DRV_VOICES + DRV_VOICE_SIZE * (uint32_t)d;
        if (*app_g(v) == 0xFF)
            continue;
        const uint32_t obj = app_r32(v + 0x2C);
        if (obj < AX_VPB_BASE || obj >= AX_VPB_BASE + 64u * AX_VPB_STRIDE || (obj - AX_VPB_BASE) % AX_VPB_STRIDE)
            continue;
        drv[(obj - AX_VPB_BASE) / AX_VPB_STRIDE] = (int8_t)d;
    }
    int eng = 0, one = 0;
    s_d.last_n = 0;
    for (int i = 0; i < l->n; i++) {
        nax_rnd_voice_in *e = &l->v[i];
        const int d = e->voice < 64 ? drv[e->voice] : -1;
        if (d < 0)
            continue;
        s_d.voices_seen++;
        const uint32_t v = st + DRV_VOICES + DRV_VOICE_SIZE * (uint32_t)d;
        const uint8_t state = *app_g(v);
        dir_t dd;
        memset(&dd, 0, sizeof dd);
        int kind = 0;
        if (state == 3) { /* the track path: an engine on its slot's track */
            const uint8_t track = *app_g(v + 6);
            if (track < 4) {
                const uint32_t m = *app_g(SIM_BSS(SLOTS) + SLOT_SIZE * track + 1u);
                if (m < 64 && s_d.mach[m].ok && s_d.lists - s_d.stamp[m] <= FRESH_LISTS)
                    dd = s_d.mach[m], kind = 1;
            }
        } else if (s_d.voice[d].ok) { /* the note path: a placed one-shot */
            dd = s_d.voice[d], kind = 2;
            /* (one of a machine's own: it goes on where that machine is now, as a sound it makes; the console keeps
             * the pan it started with) */
            const uint32_t m = dd.src >= 1u && dd.src <= 64u ? dd.src - 1u : 64u;
            if (m < 64 && s_d.mach[m].ok && s_d.lists - s_d.stamp[m] <= FRESH_LISTS)
                dd.az = s_d.mach[m].az, dd.el = s_d.mach[m].el, dd.dist = s_d.mach[m].dist;
        }
        if (!kind)
            continue;
        if (views > 1) {   /* (a split screen, mirrored: every view is, so the game's pan of a placed voice is swapped; no place) */
            mirror_pair(e);
            continue;
        }
        e->placed = (uint8_t)kind, e->az = dd.az, e->el = dd.el, e->dist = dd.dist, e->src = dd.src;
        if (mirrored)
            mirror_voice(e);
        eng += kind == 1, one += kind == 2;
        if (s_d.last_n < 8 && (e->pb[7] == 1)) {   /* (running: word 7, as the renderer reads it) */
            s_d.last[s_d.last_n].voice = e->voice, s_d.last[s_d.last_n].kind = (uint8_t)kind;
            s_d.last[s_d.last_n].az = dd.az, s_d.last[s_d.last_n].dist = dd.dist;
            s_d.last_n++;
        }
    }
    s_d.lists_placed_engine += eng > 0;
    s_d.lists_placed_oneshot += one > 0;
}

void snd_dir_say(void)
{
    char line[512];
    int at = 0;
    for (int i = 0; i < s_d.last_n && at < (int)sizeof line - 64; i++)
        at += snprintf(line + at, sizeof line - (size_t)at, "%s voice %d %s at %+.0f degrees, %.0f away", i ? ";" : "",
                       s_d.last[i].voice, s_d.last[i].kind == 1 ? "an engine" : "a one-shot",
                       s_d.last[i].az * (360.0 / 65536.0), s_d.last[i].dist);
    app_say("sound: spatial audio now: %d placed voices running in the last list%s%s", s_d.last_n, s_d.last_n ? ":" : "",
            s_d.last_n ? line : "");
}

void snd_dir_end_say(void)
{
    app_say("sound: spatial audio's directions: one-shots queued with their sender's direction %llu, at another sender's pan "
            "(placeless: the front pair, the console's pan) %llu, with none %llu, lost in the queue %llu; their voices "
            "placed %llu (a channel pan moved before the start: %llu); lists with an engine placed %llu, with a one-shot "
            "placed %llu, with more than one view (plain stereo) %llu",
            (unsigned long long)s_d.q_placed, (unsigned long long)s_d.q_other, (unsigned long long)s_d.q_none,
            (unsigned long long)s_d.q_mismatch, (unsigned long long)s_d.voice_placed,
            (unsigned long long)s_d.voice_panmismatch, (unsigned long long)s_d.lists_placed_engine,
            (unsigned long long)s_d.lists_placed_oneshot, (unsigned long long)s_d.lists_views);
}
