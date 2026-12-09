/* app_sound_render.c: the sound renderer in the program (sound-4; the renderer: audio/src/render.c, nax/render.h).
 *
 * The game's thread: with the renderer on, the game's DSP is the AX mixer's control step (app_sound.c), the records
 * (app_sound_records.c) are made for each list, and here each list's record becomes the renderer's: every voice the
 * DSP runs or the CPU wrote, its PB as the DSP reads it, the words the CPU wrote, its gain (the player's mix, the
 * menus' gate: app_sound.c race_sounds_gain), the aux effects' settings read from the game's AXFX structs.
 * The console's own wait is cut: the sound driver takes a request at an AI tick (its frame runs after that tick's list
 * was sent) and the sync copies what it set into the PBs at the next tick, so on the console a new voice is mixed one
 * list later. Natively the field's ticks run back to back, so at the end of each tick (snd_rnd_tick_end) the voices'
 * sync flags already say what the next list will carry: those words (read from the voice, AXVPB +0x138, as the sync
 * copies them: fn_800224EC) join this list's record, and the next record leaves out what was already given (the same
 * flags and values). A sound the game asks for on a step is so in the first list of its field.
 * The record goes to the device's thread through the renderer's lock-free link (nax_rnd_link): the game's thread
 * never waits; no room drops the record (counted), and the next one carries every running voice whole.
 * The device's thread: at each pull, nax_rnd_pull renders straight into the device's buffer.
 * Sources: the decompilation (fn_800224EC, fn_80022BF4, fn_8006331C, fn_80023684, fn_80025A24: the PB words, the sync
 * flags, the effects' structs), our own callers. No emulator source.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "app_core.h"
#include "app_rt.h"
#include "app_races.h"
#include "sim_arena.h"
#include "nax/render.h"
#include "sim_image.h"
#include "app_sound_render.h"
#include "app_sound_dir.h"   /* each voice's direction (spatial audio) */
#include "app_sound_acou.h"  /* (acoustics, a test word) the course's baked acoustics */
#include "../audio/src/render_fx.h"

extern __thread uint8_t *app_aram;      /* app_sound.c: the race's ARAM */
int app_sound_heard_now(void);          /* app_sound.c: the game's sound goes to the speakers now */

#define AX_PB_BASE 0x80164D60u
#define AX_PB_STRIDE 0xECu
#define AX_VPB_BASE (AX_PB_BASE + 0x8B00u)
#define AX_VPB_STRIDE 0x224u
#define AX_LIST_HEADS 0x8015D100u

int app_sound_character_forced = -1;
static int s_char = APP_CONSOLE_SOUND_DEFAULT;
static int character_now(void) { return app_sound_character_forced >= 0 ? app_sound_character_forced : s_char; }
static nax_rnd *s_rnd, *s_wavr;
void app_sound_set_character(int console)
{
    console = console != 0;
    const int was = character_now();
    s_char = console;
    if (character_now() != was)
        app_say("sound: the voices' character: %s (the setting)", character_now() ? "the console's" : "clean");
    if (s_rnd)
        nax_rnd_set_conversion(s_rnd, character_now(), 0);
    if (s_wavr)
        nax_rnd_set_conversion(s_wavr, character_now(), 0);
}
int app_sound_fx_check;
int app_sound_device_rate;
int snd_rnd_records(void) { return 1; }
nax_voice_gain snd_rnd_gain;

/* the device's side (made by snd_rnd_open, the device stopped) */
static nax_rnd_link *s_link;
static int s_open;
static int s_dev_on;                    /* the device pulls (app_sound.c s_dev_resumed) */

/* the game's side */
static nax_rnd_list s_stage;            /* the record being made */
static int s_staged;
static uint64_t s_burst;
static const void *s_race;              /* the race that handed the last record (its ARAM) */
static struct {
    int on;
    uint32_t flags;
    uint32_t mask[4];
    uint16_t w[NAX_RND_PB_WORDS];
} s_early[NAX_RND_VOICES];              /* words given a list early, left out of the next record when the same */
static double s_click_read = -1, s_click_push;
static int s_click_next;
static uint64_t s_clicks_seen;

static inline int mask_has(const uint32_t m[4], int w) { return (int)(m[w >> 5] >> (w & 31) & 1u); }
static inline void mask_set(uint32_t m[4], int w) { m[w >> 5] |= 1u << (w & 31); }
static inline void mask_clear(uint32_t m[4], int w) { m[w >> 5] &= ~(1u << (w & 31)); }
static inline uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

/* --wav's own renderer (snd_rnd_wav) */
static void (*s_wav_put)(const int16_t *lr, int frames);
static double s_wav_acc;
static uint8_t *s_wav_aram;          /* its own view of ARAM (the streams' refills held back as the device's are) */
static const void *s_wav_race;       /* the race whose ARAM the view is */

static int producing(void) { return ((s_open && s_dev_on) || s_wavr) && !sim_on_worker && !app_race_background; }

int snd_rnd_wav(double rate, void (*put)(const int16_t *lr, int frames))
{
    if (!s_wavr && (s_wavr = nax_rnd_create(rate, NULL)))
        nax_rnd_set_conversion(s_wavr, character_now(), 1);
    s_wav_put = put;
    return s_wavr ? 0 : -1;
}

static void wav_list(const nax_rnd_list *l)
{
    if (!s_wav_aram && !(s_wav_aram = (uint8_t *)malloc(NAX_RND_ARAM)))
        return;
    if (s_wav_race != (const void *)app_aram) {   /* (the first list, or another race's: the view whole) */
        memcpy(s_wav_aram, app_aram, NAX_RND_ARAM);
        s_wav_race = app_aram;
    }
    nax_rnd_apply(s_wavr, l, s_wav_aram);
    s_wav_acc += nax_rnd_list_frames(s_wavr);
    int frames = (int)s_wav_acc;
    s_wav_acc -= frames;
    float buf[2 * 512];
    int16_t out[2 * 512];
    while (frames > 0) {
        const int n = frames < 512 ? frames : 512;
        nax_rnd_render(s_wavr, buf, n);
        for (int i = 0; i < 2 * n; i++) {
            const float v = buf[i] * 32767.0f;
            out[i] = (int16_t)(v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int)lrintf(v));
        }
        s_wav_put(out, n);
        frames -= n;
    }
}

void snd_rnd_device(int running)
{
    running = running != 0;
    if (running && !s_dev_on)
        s_race = NULL, s_staged = 0;   /* (the first record: ARAM whole, the voices as they are) */
    s_dev_on = running;
}

void snd_rnd_field(void)
{
    if (producing())
        s_burst++;
}

void snd_rnd_aram(const uint8_t *aram, uint32_t dst, uint32_t len)
{
    if (producing() && s_open && s_dev_on && s_race == (const void *)aram && s_link)
        nax_rnd_link_aram(s_link, aram, dst, len);
    if (s_wavr && s_wav_aram && s_wav_race == (const void *)aram && producing() && (uint64_t)dst + len <= NAX_RND_ARAM)
        nax_rnd_aram_write(s_wavr, s_wav_aram, dst, aram + dst, len);
}

static float f32_at(uint32_t g)
{
    const uint32_t u = app_r32(g);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

/* The game sets its high-quality reverb (fn_80023684) and its delay (fn_80025A24) up again at each course (the same
 * struct, the same settings, the lines cleared): the reverb's first comb line's write place, or the delay's frame
 * index, then jumps (each list moves them by one list) and the effect's tail is gone. Followed list by list (once a list, `list` its number): each such jump is a new set-up (the generation goes
 * into the settings' serial), so the renderer's and the fx check's reverb start from silence with the game's. Without it
 * the old course's tail rang on in ours (the 12-06 fx check: the difference at two lists -14.5 dB over 14 courses,
 * -52 to -65 dB between the set-ups). */
static struct { uint64_t list; uint32_t ctx, wpos, gen; int have; } s_follow[2];
static void fx_follow(int a, uint32_t cb, uint32_t ctx, uint64_t list)
{
    if (a < 0 || a > 1 || (s_follow[a].have && s_follow[a].list == list))
        return;
    if ((cb != 0x800243C4u && cb != 0x80025854u) || !ctx || !sim_arena_has(ctx, 0x1E0)) {
        s_follow[a].have = 0;
        return;
    }
    /* (the reverb: its first comb line's write place in bytes, 640 a list; the delay (fn_80025854): its left line's
     * frame index at +0xC, one a list modulo its frames at +0) */
    const int rev = cb == 0x800243C4u;
    const uint32_t w = rev ? app_r32(ctx + 0xB4u) : app_r32(ctx + 0xCu);
    const uint32_t size = rev ? app_r32(ctx + 0xB4u + 8u) : app_r32(ctx);
    const uint32_t step = rev ? 640u : 1u;
    if (s_follow[a].have && s_follow[a].ctx == ctx && size >= step && w < size &&
        (w + size - s_follow[a].wpos) % size != (step % size) && (w + size - s_follow[a].wpos) % size != 0)
        s_follow[a].gen++;
    s_follow[a].list = list, s_follow[a].ctx = ctx, s_follow[a].wpos = w, s_follow[a].have = 1;
}

/* an aux effect's settings from the game's struct (fn_8006331C's four kinds; the structs as fn_80023684 and
 * fn_80025A24 leave them) */
static void fx_of(nax_rnd_fx *fx, int a, uint32_t cb, uint32_t ctx)
{
    memset(fx, 0, sizeof *fx);
    if (!cb || !ctx || !sim_arena_has(ctx, 0x1E0))
        return;
    fx->ctx = ctx;
    uint32_t h = 2166136261u;
#define H(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
    switch (cb) {
    case 0x800243C4u:   /* the high-quality reverb: Delay {wpos, rpos, size, buf, val} all-pass[9] at 0, comb[9] at 0xB4.
                         * (fn_80023D00 runs the lines at 0xB4 as the combs, with the coefficients at 0x16C fed back,
                         * and the lines at 0 as the all-passes with the one at 0x168; fn_80023684's C names them the
                         * other way round. Read the other way until 12-06 (sound-5): another reverb, of the same level) */
        fx->kind = NAX_FX_REVERB_HI;
        for (int i = 0; i < 9; i++) {
            const uint32_t cs = app_r32(ctx + 0xB4u + 20u * (uint32_t)i + 8u), as = app_r32(ctx + 20u * (uint32_t)i + 8u);
            fx->comb_len[i] = cs / 4u > 2u ? cs / 4u - 2u : 1u;   /* (a line of len + 2 words read 2 ahead: len) */
            fx->ap_len[i] = as / 4u > 2u ? as / 4u - 2u : 1u;
            fx->comb_coef[i] = f32_at(ctx + 0x16Cu + 4u * (uint32_t)i);
            H(cs), H(as), H(app_r32(ctx + 0x16Cu + 4u * (uint32_t)i));
        }
        fx->ap_coef = f32_at(ctx + 0x168u), fx->level = f32_at(ctx + 0x19Cu), fx->lp_coef = f32_at(ctx + 0x1A0u);
        fx->predelay = app_r32(ctx + 0x1A4u), fx->crosstalk = f32_at(ctx + 0x1A8u);
        fx->off = *app_g(ctx + 0x1C4u);
        H(app_r32(ctx + 0x168u)), H(app_r32(ctx + 0x19Cu)), H(app_r32(ctx + 0x1A0u)), H(fx->predelay);
        H(app_r32(ctx + 0x1A8u));
        if (a >= 0 && a < 2 && s_follow[a].have && s_follow[a].ctx == ctx)
            H(s_follow[a].gen);   /* (set up again by the game: fx_follow) */
        break;
    case 0x80025854u:   /* the delay: frames[3] at 0, feedback[3] at 0x18, output[3] at 0x24 (fn_80025A24) */
        fx->kind = NAX_FX_DELAY;
        for (int c = 0; c < 3; c++) {
            fx->frames[c] = app_r32(ctx + 4u * (uint32_t)c);
            fx->feedback[c] = (int32_t)app_r32(ctx + 0x18u + 4u * (uint32_t)c);
            fx->output[c] = (int32_t)app_r32(ctx + 0x24u + 4u * (uint32_t)c);
            H(fx->frames[c]), H(fx->feedback[c]), H(fx->output[c]);
        }
        if (a >= 0 && a < 2 && s_follow[a].have && s_follow[a].ctx == ctx)
            H(s_follow[a].gen);   /* (set up again by the game: fx_follow) */
        break;
    case 0x80024E3Cu:   /* the standard reverb: Delay all_pass[6] at 0, comb[6] at 0x78 (fn_800244C8) */
        fx->kind = NAX_FX_REVERB_STD;
        for (int i = 0; i < 6; i++) {
            const uint32_t cs = app_r32(ctx + 0x78u + 20u * (uint32_t)i + 8u), as = app_r32(ctx + 20u * (uint32_t)i + 8u);
            fx->comb_len[i] = cs / 4u > 2u ? cs / 4u - 2u : 1u;
            fx->ap_len[i] = as / 4u > 2u ? as / 4u - 2u : 1u;
            fx->comb_coef[i] = f32_at(ctx + 0xF4u + 4u * (uint32_t)i);
            H(cs), H(as), H(app_r32(ctx + 0xF4u + 4u * (uint32_t)i));
        }
        fx->ap_coef = f32_at(ctx + 0xF0u), fx->level = f32_at(ctx + 0x118u), fx->lp_coef = f32_at(ctx + 0x11Cu);
        fx->predelay = app_r32(ctx + 0x120u);
        fx->k_in = f32_at(0x801A6FE8u), fx->k_mix = f32_at(0x801A6FECu);   /* (fn_800248D4's own constants) */
        fx->off = *app_g(ctx + 0x13Cu);
        H(app_r32(ctx + 0xF0u)), H(app_r32(ctx + 0x118u)), H(app_r32(ctx + 0x11Cu)), H(fx->predelay);
        break;
    case 0x80025504u:   /* the chorus: base delay, variation, period at 0x90, 0x94, 0x98 (fn_80025440) */
        fx->kind = NAX_FX_CHORUS;
        for (int i = 0; i < 3; i++)
            fx->raw[i] = app_r32(ctx + 0x90u + 4u * (uint32_t)i), H(fx->raw[i]);
        break;
    default:
        fx->kind = 7;   /* (a callback of another's: said by the renderer) */
        break;
    }
    H(cb), H(ctx);
#undef H
    (void)a;
    fx->serial = h;   /* (the settings' hash: another set-up, another serial) */
}

void snd_rnd_stage(const snd_record *r, const uint8_t *pbs, const uint32_t *flags)
{
    if (!producing())
        return;
    nax_rnd_list *l = &s_stage;
    memset(l, 0, offsetof(nax_rnd_list, v));
    l->number = r->number;
    const snd_voice_change *ch[NAX_RND_VOICES] = {0};
    for (int i = 0; i < r->n; i++)
        if (r->v[i].voice < NAX_RND_VOICES)
            ch[r->v[i].voice] = &r->v[i];
    for (int v = 0; v < NAX_RND_VOICES; v++) {
        const uint8_t *p = pbs + AX_PB_STRIDE * (uint32_t)v;
        const int running = be16(p + 2 * NAX_PB_RUNNING) == 1;
        if (!running && !ch[v]) {
            s_early[v].on = 0;
            continue;
        }
        nax_rnd_voice_in *e = &l->v[l->n];
        e->voice = (uint8_t)v;
        for (int w = 0; w < NAX_RND_PB_WORDS; w++)
            e->pb[w] = be16(p + 2 * w);
        if (ch[v])
            memcpy(e->mask, ch[v]->mask, sizeof e->mask);
        else
            memset(e->mask, 0, sizeof e->mask);
        if (s_early[v].on) {   /* (given a list early: the same flags and values are not given again) */
            if (flags && flags[v] == s_early[v].flags)
                for (int w = 0; w < NAX_RND_PB_WORDS; w++)
                    if (mask_has(s_early[v].mask, w) && e->pb[w] == s_early[v].w[w])
                        mask_clear(e->mask, w);
            s_early[v].on = 0;
        }
        e->gain = 32768;
        if (running && snd_rnd_gain) {
            uint16_t full[NAX_PB_WORDS] = {0};
            memcpy(full, e->pb, sizeof e->pb);
            e->gain = snd_rnd_gain(NULL, AX_PB_BASE + AX_PB_STRIDE * (uint32_t)v, full);
        }
        l->n++;
    }
    for (int a = 0; a < 2; a++) {
        fx_follow(a, r->aux_cb[a], r->aux_ctx[a], r->number);
        fx_of(&l->fx[a], a, r->aux_cb[a], r->aux_ctx[a]);
    }
    s_staged = 1;
}

/* the sync's words for a set of flags (app_sound_records.c) */
void snd_sync_mask(uint32_t f, uint32_t m[4]);

void snd_rnd_tick_end(void)
{
    if (!producing() || !s_staged)
        return;
    s_staged = 0;
    nax_rnd_list *l = &s_stage;
    /* what the driver set in this tick's frame, for the next list (lists 1..31: list 0's voices are not synced) */
    for (uint32_t li = 1; li < 32; li++) {
        uint32_t node = app_r32(AX_LIST_HEADS + 4u * li);
        for (int n = 0; node && n < NAX_RND_VOICES; n++, node = app_r32(node)) {
            if (node < AX_VPB_BASE || node >= AX_VPB_BASE + NAX_RND_VOICES * AX_VPB_STRIDE)
                break;
            const uint32_t v = app_r32(node + 0x18), f = app_r32(node + 0x1C);
            if (v >= NAX_RND_VOICES || !f)
                continue;
            uint32_t m[4] = {0, 0, 0, 0};
            snd_sync_mask(f, m);
            nax_rnd_voice_in *e = NULL;
            for (int i = 0; i < l->n && !e; i++)
                if (l->v[i].voice == v)
                    e = &l->v[i];
            if (!e) {   /* (not in this list: its PB as the DSP left it, then the words) */
                if (l->n >= NAX_RND_VOICES)
                    continue;
                e = &l->v[l->n++];
                memset(e, 0, sizeof *e);
                e->voice = (uint8_t)v, e->gain = 32768;
                const uint8_t *p = app_g(AX_PB_BASE + AX_PB_STRIDE * v);
                for (int w = 0; w < NAX_RND_PB_WORDS; w++)
                    e->pb[w] = be16(p + 2 * w);
            }
            s_early[v].on = 1, s_early[v].flags = f;
            memcpy(s_early[v].mask, m, sizeof m);
            const uint8_t *img = app_g(node + 0x138u);
            for (int w = 0; w < NAX_RND_PB_WORDS; w++)
                if (mask_has(m, w)) {
                    e->pb[w] = s_early[v].w[w] = be16(img + 2 * w);
                    mask_set(e->mask, w);
                }
            /* (its gain also when the game started it in this tick: the renderer starts a voice at its record's gain
             * at once, so a start given 32768 here was heard a list at full level wherever the mix holds it lower:
             * every voice the game started under the menus' gate or in a standing race, a music voice with Music off
             * or turned down, an effect with Sound Effects Volume under 100. crackle-1, 2026-12-08: the owner's
             * crackle with Music off, 5-15 ms bursts up to -18 dBFS peak in the menu's silence) */
            if (e->pb[NAX_PB_RUNNING] == 1 && e->gain == 32768 && snd_rnd_gain) {
                uint16_t full[NAX_PB_WORDS] = {0};
                memcpy(full, e->pb, sizeof e->pb);
                e->gain = snd_rnd_gain(NULL, AX_PB_BASE + AX_PB_STRIDE * v, full);
            }
        }
    }
    snd_dir_fill(l);   /* (each voice's direction: spatial audio) */
    snd_acou_fill(l);  /* (acoustics: --sound-acoustics; off: the list's acou field all 0) */
    l->burst = s_burst;
    l->heard = (uint8_t)app_sound_heard_now();
    l->resync = s_race != (const void *)app_aram;
    s_race = app_aram;
    if (s_click_next) {
        l->click = 1, s_click_next = 0;
    }
    l->pushed_ms = nax_rnd_clock_ms();
    if (l->click)
        s_click_push = l->pushed_ms;
    if (s_open && s_dev_on && !nax_rnd_link_push(s_link, l, app_aram))
        s_race = NULL;   /* (dropped: the next one carries ARAM whole again, to be safe) */
    if (s_wavr)
        wav_list(l);
}

void snd_rnd_click(double read_ms)
{
    s_click_read = read_ms;
    s_click_next = 1;
}

void snd_rnd_level(float level)
{
    if (s_rnd)
        nax_rnd_set_level(s_rnd, level);
}

void snd_rnd_race_free(void)
{
    if (s_race == (const void *)app_aram)
        s_race = NULL;
}

/* ---- the device's thread ---- */
static struct {
    double ms, most;
    uint64_t pulls, frames;
} s_cost;

int snd_rnd_open(double rate, int channels, int way)
{
    if (s_rnd)
        nax_rnd_destroy(s_rnd), s_rnd = NULL;
    if (s_link)
        nax_rnd_link_destroy(s_link), s_link = NULL;
    s_link = nax_rnd_link_create();
    s_rnd = s_link ? nax_rnd_create(rate, s_link) : NULL;
    s_open = s_rnd != NULL;
    if (s_rnd) {
        nax_rnd_set_conversion(s_rnd, character_now(), 1);
        nax_rnd_set_channels(s_rnd, channels);
        nax_rnd_set_surround(s_rnd, way);
        extern int app_sound_crackle_trace;   /* app_sound.c (--sound-crackle-trace) */
        nax_rnd_set_trace(s_rnd, app_sound_crackle_trace);
        extern int app_sound_headroom_trace;   /* app_sound.c (--sound-headroom-trace) */
        nax_rnd_set_headroom_trace(s_rnd, app_sound_headroom_trace);
        extern int app_sound_headroom_off;     /* app_sound.c (--sound-headroom-off) */
        nax_rnd_set_headroom(s_rnd, !app_sound_headroom_off);
        if (app_sound_headroom_off)
            app_say("sound: the output's headroom off (--sound-headroom-off): the levels as before fidelity-1");
        app_say("sound: the voices' character: %s%s", character_now() ? "the console's (linear onto 32 kHz)" : "clean (the sinc)",
                app_sound_character_forced >= 0 ? " (--sound-character)" : "");
    }
    s_dev_on = 0;
    s_race = NULL, s_staged = 0;
    memset(s_early, 0, sizeof s_early);
    memset(&s_cost, 0, sizeof s_cost);
    return s_open ? 0 : -1;
}

void snd_rnd_set_way(int way)
{
    if (s_rnd)
        nax_rnd_set_surround(s_rnd, way);
}

void snd_rnd_pull(int16_t *lr, int frames)
{
    float buf[8 * 512];
    const int nch = nax_rnd_channels(s_rnd);
    while (frames > 0) {
        const int n = frames < 512 ? frames : 512;
        const double t0 = nax_rnd_clock_ms();
        nax_rnd_pull(s_rnd, buf, n, t0);
        const double dt = nax_rnd_clock_ms() - t0;
        s_cost.ms += dt, s_cost.most = dt > s_cost.most ? dt : s_cost.most;
        s_cost.pulls++, s_cost.frames += (uint64_t)n;
        for (int i = 0; i < nch * n; i++) {
            const float v = buf[i] * 32767.0f;
            lr[i] = (int16_t)(v >= 32767.0f ? 32767 : v <= -32768.0f ? -32768 : (int)lrintf(v));
        }
        lr += nch * n, frames -= n;
    }
}

void snd_rnd_say(void)
{
    if (!s_rnd)
        return;
    const char *line = nax_rnd_said(s_rnd);
    if (line)
        app_say("sound: %s", line);
    {   /* (--sound-crackle-trace) the discontinuities at the renderer's output, each said */
        char t[640];
        for (int k = 0; k < 8 && nax_rnd_trace_take(s_rnd, t, sizeof t); k++)
            app_say(strncmp(t, "headroom:", 9) ? "sound: crackle trace: %s" : "sound: %s", t);   /* (fidelity-1's too) */
    }
    const nax_rnd_counts c = nax_rnd_counts_now(s_rnd);
    if (c.clicks != s_clicks_seen) {
        s_clicks_seen = c.clicks;
        app_say("sound: click test (the renderer): the press read -> its list handed over %.2f ms, -> to the device %.2f ms "
                "(at %.2f ms into that pull's buffer): read -> hand-off %.2f ms", s_click_push - s_click_read,
                c.click_handoff_ms, c.click_offset_ms, s_click_push - s_click_read + c.click_handoff_ms);
    }
}

double snd_rnd_last_handoff_ms(void) { return s_rnd ? nax_rnd_counts_now(s_rnd).last_lateness_ms : 0.0; }

void snd_rnd_end_say(void)
{
    if (!s_rnd)
        return;
    const nax_rnd_counts c = nax_rnd_counts_now(s_rnd);
    const nax_rnd_link_counts k = nax_rnd_link_counts_now(s_link);
    double pc[3] = {0, 0, 0};   /* the fields' hand-off: p50, p95, p99 (ms, a bin's top) */
    const double want[3] = {0.50, 0.95, 0.99};
    for (int q = 0; q < 3; q++) {
        uint64_t sum = 0;
        for (int b = 0; b < NAX_RND_HANDOFF_BINS; b++)
            if ((sum += c.handoff_bins[b]) >= (uint64_t)ceil(want[q] * (double)c.handoff_n)) {
                pc[q] = (b + 1) * NAX_RND_HANDOFF_BIN_MS;
                break;
            }
    }
    const double secs = s_cost.frames ? (double)s_cost.frames / (nax_rnd_list_frames(s_rnd) * NAX_AI_RATE / NAX_FRAME_SAMPLES) : 0;
    app_say("sound: the renderer over the run: lists %llu (%llu fields; %llu applied at once behind a later field), the "
            "fields' first lists from their hand-over to the device %.2f ms on average (p50 %.1f, p95 %.1f, p99 %.1f, %.2f at "
            "most); not heard %llu; stalls %llu; starts %llu, stops %llu, joined running %llu, streams moved to the game's "
            "place %llu (%llu of them behind it), ghosts taken %llu; limiter %llu samples (the console's compressor fell "
            "%llu times; the mix's peak before the limiter %.3f); the streams' refills %llu, landing where ours had read "
            "already %llu, held back until ours had passed %llu; "
            "records %llu (dropped %llu), ARAM %llu writes %.1f MB, whole copies %llu (log full %llu)",
            (unsigned long long)c.lists, (unsigned long long)c.bursts, (unsigned long long)c.late_flushed,
            c.handoff_n ? c.handoff_sum_ms / (double)c.handoff_n : 0.0, pc[0], pc[1], pc[2], c.handoff_max_ms,
            (unsigned long long)c.unheard_lists, (unsigned long long)c.hitches, (unsigned long long)c.starts,
            (unsigned long long)c.stops, (unsigned long long)c.joins, (unsigned long long)c.reanchored, (unsigned long long)c.reanchored_behind, (unsigned long long)c.ghosts_stolen,
            (unsigned long long)c.limiter_samples, (unsigned long long)c.compressor_hits, (double)c.peak,
            (unsigned long long)c.stream_writes, (unsigned long long)c.stream_stale, (unsigned long long)c.stream_held, (unsigned long long)k.pushed, (unsigned long long)k.dropped,
            (unsigned long long)k.aram_entries, (double)k.aram_bytes / 1e6, (unsigned long long)k.aram_copies,
            (unsigned long long)k.aram_overflows);
    {   /* (fidelity-1) the mix's headroom by stage: where the sound went over full scale */
        static const char *const what[NAX_RND_HEAD_STAGES] = {"the game's mix", "with the acoustics", "after the console's compressor",
                                                              "with spatial audio's placed", "the conversion to the device's rate"};
        char b[900];
        int n = snprintf(b, sizeof b, "sound: the mix's headroom (by stage: the largest sample, frames over full scale in "
                         "moments 100 ms apart, frames over the limiter's 0.9):");
        for (int st = 0; st < NAX_RND_HEAD_STAGES && n < (int)sizeof b - 120; st++) {
            const nax_rnd_head *h = &c.head[st];
            if (st == NAX_RND_HEAD_CONV && fabs(nax_rnd_list_frames(s_rnd) * NAX_AI_RATE / NAX_FRAME_SAMPLES - NAX_RND_MIX_RATE) < 1.0)
                n += snprintf(b + n, sizeof b - (size_t)n, "; %s: none (the device at the mix's rate)", what[st]);
            else
                n += snprintf(b + n, sizeof b - (size_t)n, "%s %s %.3f, %llu in %llu, %llu", st ? ";" : "", what[st],
                              (double)h->peak, (unsigned long long)h->over, (unsigned long long)h->moments,
                              (unsigned long long)h->over09);
        }
        app_say("%s", b);
    }
    /* (crackle-1) what a player's log needs to show crackles: the discontinuities the renderer's own output had */
    app_say("sound: the renderer's output: %llu discontinuities (a second difference over %.0f times its level in the 10 ms "
            "before and after and over %.3f of full scale; a sound's own sharp attack out of silence counts too), %.2f a minute of "
            "sound; the largest %.4f at %.1f s of sound%s", (unsigned long long)c.crackles, (double)NAX_RND_CK_RATIO,
            (double)NAX_RND_CK_FLOOR, secs > 0 ? (double)c.crackles * 60.0 / secs : 0.0, (double)c.crackle_most,
            (double)c.crackle_most_frame / NAX_RND_MIX_RATE, nax_rnd_trace_lost(s_rnd) ? " (some trace lines lost)" : "");
    app_say("sound: the renderer: the game's lists %llu in %.1f s of the device's time (%.2f a second; the console's %.2f)",
            (unsigned long long)c.lists, secs, secs > 0 ? (double)c.lists / secs : 0.0, NAX_AI_RATE / NAX_FRAME_SAMPLES);
    app_say("sound: the renderer's time on the device's thread: %.1f us a pull on average (%.2f ms at most, %llu pulls), "
            "%.2f ms per second of sound", s_cost.pulls ? 1000.0 * s_cost.ms / (double)s_cost.pulls : 0.0, s_cost.most,
            (unsigned long long)s_cost.pulls, secs > 0 ? s_cost.ms / secs : 0.0);
    static const char *const way[3] = {"stereo", "speakers", "headphones"};
    const int w = nax_rnd_surround(s_rnd) & NAX_SUR_WAY;
    app_say("sound: spatial audio over the run: %s%s on %d channels; voices started or joined with a direction %llu; mix frames "
            "with some sound placed %llu (%.1f s); sources given a place %llu, the most at once %u, voices left plain for "
            "want of a place %llu, source frames %llu, filter moves %llu", way[w >= 0 && w <= 2 ? w : 0],
            nax_rnd_surround(s_rnd) & NAX_SUR_NO_AIR ? " (no air)" : "", nax_rnd_channels(s_rnd),
            (unsigned long long)c.placed_starts, (unsigned long long)c.behind_frames,
            (double)c.behind_frames / NAX_RND_MIX_RATE, (unsigned long long)c.sources_opened, (unsigned)c.sources_most,
            (unsigned long long)c.sources_full, (unsigned long long)c.source_frames, (unsigned long long)c.filter_moves);
    if (snd_acou_ever()) { /* (acoustics) */
        snd_acou_say();
        app_say("sound: acoustics in the renderer: the reflections' sources rendered %llu frames (%.1f s), their filter "
                "moves %llu", (unsigned long long)c.acou_refl_frames, (double)c.acou_refl_frames / NAX_RND_MIX_RATE,
                (unsigned long long)c.acou_refl_moves);
    }
}

/* ---- which effects the game chose (always: a line when they change) ---- */
#define AX_AUX_CB 0x801A6AC0u          /* aux A, B callbacks; +8 their contexts (fn_80020FA4) */
#define SND_DRIVER_STATE 0x801A6C80u   /* the sound driver's state (a pointer): +0x448+0x28.. its choice (fn_8006331C) */

static const char *fx_name(uint32_t kind)
{
    static const char *const n[] = {"none", "standard reverb", "high-quality reverb", "chorus", "delay"};
    return kind < 5 ? n[kind] : "another callback";
}

static int fx_words(char *b, size_t n, const nax_rnd_fx *f)
{
    switch (f->kind) {
    case NAX_FX_REVERB_STD:
    case NAX_FX_REVERB_HI:
        return snprintf(b, n, "%s (level %.2f, comb gains %.3f/%.3f, all-pass %.2f, low-pass %.3f, pre-delay %u%s)",
                        fx_name(f->kind), f->level, f->comb_coef[0], f->comb_coef[1], f->ap_coef, f->lp_coef,
                        f->predelay, f->off ? ", off" : "");
    case NAX_FX_CHORUS:
        return snprintf(b, n, "chorus (base %u ms, variation %u, period %u ms)", f->raw[0], f->raw[1], f->raw[2]);
    case NAX_FX_DELAY:
        return snprintf(b, n, "delay (%u/%u frames, feedback %d/%d, output %d/%d of 128)", f->frames[0], f->frames[1],
                        f->feedback[0], f->feedback[1], f->output[0], f->output[1]);
    default:
        return snprintf(b, n, "%s", fx_name(f->kind));
    }
}

void snd_fx_watch(void)
{
    if (sim_on_worker || app_race_background)
        return;
    static uint32_t was[6];
    static int seen;
    uint32_t now[6];
    for (int k = 0; k < 2; k++)
        now[k] = app_r32(AX_AUX_CB + 4u * (uint32_t)k), now[2 + k] = app_r32(AX_AUX_CB + 8u + 4u * (uint32_t)k);
    const uint32_t st = app_r32(SND_DRIVER_STATE);
    now[4] = st && sim_arena_has(st + 0x448u, 0x30) ? app_r32(st + 0x448u + 0x28u) : 0xFFFFFFFFu;
    now[5] = *app_g(SIM_R + 6u);
    if (seen && !memcmp(now, was, 5 * sizeof now[0]))
        return;
    seen = 1;
    memcpy(was, now, sizeof was);
    nax_rnd_fx a, b;
    fx_of(&a, 0, now[0], now[2]);
    fx_of(&b, 1, now[1], now[3]);
    char wa[200], wb[200];
    fx_words(wa, sizeof wa, &a);
    fx_words(wb, sizeof wb, &b);
    app_say("sound: the aux effects now: A %s, B %s; the sound driver's choice: kinds %u/%u, bank %u, entry %u (the "
            "race's course word %u)", wa, wb, now[4] >> 24, now[4] >> 16 & 0xFFu, now[4] >> 8 & 0xFFu, now[4] & 0xFFu,
            now[5]);
}

/* ---- --sound-fx-check: the game's own effects (the exact mixer's way: their callbacks run on the game's CPU) against
 * this program's at 32 kHz. Each list's aux send (what the effect is given) goes through rfx; the next list's aux
 * return (what the game's callback made of it) is compared with that. ---- */
static struct {
    rfx fx[2];
    float out[2][2][NAX_FRAME_SAMPLES];   /* ours for the last send: aux, channel */
    float out2[2][2][NAX_FRAME_SAMPLES];  /* ours for the send before it */
    float g[2][2][NAX_FRAME_SAMPLES];     /* the game's return read this list */
    double err_lag[2][8][3];              /* the error against ours for this list's send (0), the last (1), the one before (2) */
    float dry[2][2][NAX_FRAME_SAMPLES];   /* the last send itself */
    int have[2];
    uint32_t kind[2];
    double sig[2][8], err[2][8], err_dry[2][8];
    uint64_t lists[2][8];
    /* by band (32 kHz, one-pole splits at 500 Hz and 4 kHz): the game's return and the error, per aux and channel */
    float lp[2][2][6];                    /* the return's 500 and 4k states, the error's, ours' */
    double sig_b[2][8][3], err_b[2][8][3], ours_b[2][8][3];
    /* (sound-5) since the last totals: the return and the error at two lists; the lists where the error was near the
     * return's own level (said, the first few); the game's high-quality reverb's first comb line: how far its write
     * place moved between two lists (one list: 160 samples), its lines found cleared (a new set-up of the same struct) */
    double iv_sig[2], iv_err[2];
    uint64_t list_n, bursts[2];
    uint32_t wpos[2];
    int wpos_have[2];
    uint64_t moved[2][4];                 /* 0, 160, 320 samples, other */
    uint64_t cleared[2];
} s_chk;

static void read_bus(uint32_t g, float *o)
{
    for (int i = 0; i < NAX_FRAME_SAMPLES; i++)
        o[i] = (float)(int32_t)app_r32(g + 4u * (uint32_t)i);
}

void snd_fx_check_say(void)
{
    for (int a = 0; a < 2; a++)
        if (s_chk.iv_sig[a] > 0)
            app_say("sound: fx check: aux %c since the totals before (to list %llu): the return %.1f dBFS, the difference "
                    "at two lists %.1f dB; lists with a burst of error %llu; the game's reverb line moved 0 / 1 / 2 lists' "
                    "worth / other: %llu / %llu / %llu / %llu, its lines found cleared %llu", 'A' + a,
                    (unsigned long long)s_chk.list_n,
                    10.0 * log10(s_chk.iv_sig[a] / (32768.0 * 32768.0) + 1e-30) - 10.0 * log10(4000.0 * 2 * NAX_FRAME_SAMPLES),
                    10.0 * log10(s_chk.iv_err[a] / s_chk.iv_sig[a] + 1e-30), (unsigned long long)s_chk.bursts[a],
                    (unsigned long long)s_chk.moved[a][0], (unsigned long long)s_chk.moved[a][1],
                    (unsigned long long)s_chk.moved[a][2], (unsigned long long)s_chk.moved[a][3],
                    (unsigned long long)s_chk.cleared[a]);
    memset(s_chk.iv_sig, 0, sizeof s_chk.iv_sig), memset(s_chk.iv_err, 0, sizeof s_chk.iv_err);
    for (int a = 0; a < 2; a++)
        for (int k = 0; k < 8; k++)
            if (s_chk.lists[a][k] && s_chk.sig[a][k] > 0)
                app_say("sound: fx check: aux %c %s over %llu lists: the game's return against ours %.1f dB (against its "
                        "send, dry: %.1f dB)", 'A' + a, fx_name((uint32_t)k), (unsigned long long)s_chk.lists[a][k],
                        10.0 * log10(s_chk.err[a][k] / s_chk.sig[a][k] + 1e-30),
                        10.0 * log10(s_chk.err_dry[a][k] / s_chk.sig[a][k] + 1e-30));
    for (int a = 0; a < 2; a++)   /* (which send the game's return is the work of: the smallest error says it) */
        for (int k = 0; k < 8; k++)
            if (s_chk.lists[a][k] && s_chk.sig[a][k] > 0)
                app_say("sound: fx check: aux %c %s, the return against ours for this list's send / the last / the one "
                        "before: %.1f / %.1f / %.1f dB", 'A' + a, fx_name((uint32_t)k),
                        10.0 * log10(s_chk.err_lag[a][k][0] / s_chk.sig[a][k] + 1e-30),
                        10.0 * log10(s_chk.err_lag[a][k][1] / s_chk.sig[a][k] + 1e-30),
                        10.0 * log10(s_chk.err_lag[a][k][2] / s_chk.sig[a][k] + 1e-30));
    static const char *const band[3] = {"below 500 Hz", "500 Hz-4 kHz", "above 4 kHz"};
    for (int a = 0; a < 2; a++)
        for (int k = 0; k < 8; k++)
            for (int b = 0; b < 3; b++)
                if (s_chk.lists[a][k] && s_chk.sig_b[a][k][b] > 0)
                    app_say("sound: fx check: aux %c %s, %s: the game's return %.1f dBFS, ours %+.1f dB against its "
                            "level, the difference against it %.1f dB",
                            'A' + a, fx_name((uint32_t)k), band[b],
                            10.0 * log10(s_chk.sig_b[a][k][b] / ((double)s_chk.lists[a][k] * 2 * NAX_FRAME_SAMPLES) /
                                         (32768.0 * 32768.0) + 1e-30),
                            10.0 * log10(s_chk.ours_b[a][k][b] / s_chk.sig_b[a][k][b] + 1e-30),
                            10.0 * log10(s_chk.err_b[a][k][b] / s_chk.sig_b[a][k][b] + 1e-30));
}

void snd_fx_check_list(void)
{
    if (!app_sound_fx_check || sim_on_worker || app_race_background)
        return;
    const snd_record *r = snd_rec_last();
    if (!r)
        return;
    uint32_t send[2], ret[2];
    nax_list_aux(r->list, r->list_words, send, ret);
    for (int a = 0; a < 2; a++) {
        if (!send[a] || !ret[a] || !sim_arena_has(send[a], 3 * 640) || !sim_arena_has(ret[a], 3 * 640))
            continue;
        if (r->aux_cb[a] == 0x800243C4u && r->aux_ctx[a] && sim_arena_has(r->aux_ctx[a], 0x1E0)) {
            /* (the game's first comb line, 0xB4: its write place and size in bytes, its last output) */
            const uint32_t c0 = r->aux_ctx[a] + 0xB4u, w = app_r32(c0), size = app_r32(c0 + 8u), val = app_r32(c0 + 16u);
            if (s_chk.wpos_have[a] && size) {
                const uint32_t d = (w + size - s_chk.wpos[a]) % size / 4u;
                s_chk.moved[a][d == 0 ? 0 : d == 160u % (size / 4u) ? 1 : d == 320u % (size / 4u) ? 2 : 3]++;
                if (w == 0 && val == 0 && d != 160u % (size / 4u))
                    s_chk.cleared[a]++;
                if (d != 160u % (size / 4u) && s_chk.moved[a][0] + s_chk.moved[a][2] + s_chk.moved[a][3] <= 12)
                    app_say("sound: fx check: aux %c: the game's reverb line moved %u samples since the list before (160 a "
                            "list) at list %llu (last output %08X)", 'A' + a, d, (unsigned long long)s_chk.list_n, val);
            }
            s_chk.wpos[a] = w, s_chk.wpos_have[a] = 1;
        }
        if (s_chk.have[a]) {   /* the game's return now: its callback's work on the last send */
            float (*g)[NAX_FRAME_SAMPLES] = s_chk.g[a];
            read_bus(ret[a], g[0]);
            read_bus(ret[a] + 640u, g[1]);
            const uint32_t k = s_chk.kind[a] < 8 ? s_chk.kind[a] : 7;
            double l_sig = 0, l_err = 0;
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
                    const double e2 = (double)g[c][i] - s_chk.out2[a][c][i];
                    l_sig += (double)g[c][i] * g[c][i], l_err += e2 * e2;
                }
            s_chk.iv_sig[a] += l_sig, s_chk.iv_err[a] += l_err;
            if (l_sig > 2.0 * NAX_FRAME_SAMPLES * 100.0 * 100.0 && l_err > 0.25 * l_sig && s_chk.bursts[a]++ < 12)
                app_say("sound: fx check: aux %c %s: a burst of error at list %llu: the return %.1f dBFS, the error %.1f dB "
                        "of it", 'A' + a, fx_name(k), (unsigned long long)s_chk.list_n,
                        10.0 * log10(l_sig / (2.0 * NAX_FRAME_SAMPLES) / (32768.0 * 32768.0)), 10.0 * log10(l_err / l_sig));
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
                    const double e = (double)g[c][i] - s_chk.out[a][c][i], d = (double)g[c][i] - s_chk.dry[a][c][i];
                    s_chk.sig[a][k] += (double)g[c][i] * g[c][i];
                    s_chk.err[a][k] += e * e;
                    s_chk.err_dry[a][k] += d * d;
                    const double e2 = (double)g[c][i] - s_chk.out2[a][c][i];
                    s_chk.err_lag[a][k][1] += e * e, s_chk.err_lag[a][k][2] += e2 * e2;
                    float *lp = s_chk.lp[a][c];   /* (one-pole: 500 Hz and 4 kHz at 32 kHz) */
                    lp[0] += 0.0937f * ((float)g[c][i] - lp[0]), lp[1] += 0.5446f * ((float)g[c][i] - lp[1]);
                    /* (by band against ours for the send before the last: the game's return is that send's work, the
                     * delay's error -18 dB there, +3 dB at the other two: stage11's drive) */
                    lp[2] += 0.0937f * ((float)e2 - lp[2]), lp[3] += 0.5446f * ((float)e2 - lp[3]);
                    const float o2 = s_chk.out2[a][c][i];
                    lp[4] += 0.0937f * (o2 - lp[4]), lp[5] += 0.5446f * (o2 - lp[5]);
                    const double ob[3] = {lp[4], lp[5] - lp[4], o2 - lp[5]};
                    const double gb[3] = {lp[0], lp[1] - lp[0], (double)g[c][i] - lp[1]};
                    const double eb[3] = {lp[2], lp[3] - lp[2], e2 - lp[3]};
                    for (int b = 0; b < 3; b++)
                        s_chk.sig_b[a][k][b] += gb[b] * gb[b], s_chk.err_b[a][k][b] += eb[b] * eb[b],
                        s_chk.ours_b[a][k][b] += ob[b] * ob[b];
                }
            s_chk.lists[a][k]++;
        }
        const int had = s_chk.have[a];
        const uint32_t k_was = s_chk.kind[a] < 8 ? s_chk.kind[a] : 7;
        memcpy(s_chk.out2[a], s_chk.out[a], sizeof s_chk.out2[a]);
        nax_rnd_fx set;
        fx_follow(a, r->aux_cb[a], r->aux_ctx[a], r->number);
        fx_of(&set, a, r->aux_cb[a], r->aux_ctx[a]);
        read_bus(send[a], s_chk.dry[a][0]);
        read_bus(send[a] + 640u, s_chk.dry[a][1]);
        memcpy(s_chk.out[a], s_chk.dry[a], sizeof s_chk.out[a]);
        if (set.kind == NAX_FX_NONE)
            memset(s_chk.out[a], 0, sizeof s_chk.out[a]);
        else if (rfx_setup(&s_chk.fx[a], &set, 32000.0))
            rfx_process(&s_chk.fx[a], s_chk.out[a][0], s_chk.out[a][1], NAX_FRAME_SAMPLES);
        else
            memset(s_chk.out[a], 0, sizeof s_chk.out[a]);
        if (had)   /* (the game's return against ours for this very send) */
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < NAX_FRAME_SAMPLES; i++) {
                    const double e0 = (double)s_chk.g[a][c][i] - s_chk.out[a][c][i];
                    s_chk.err_lag[a][k_was][0] += e0 * e0;
                }
        s_chk.kind[a] = set.kind;
        s_chk.have[a] = 1;
    }
    if (++s_chk.list_n % 4000 == 0)
        snd_fx_check_say();
}
