/* app_sound.c: the sound hardware under the game's own sound code (the AX library's CPU side, CRI ADX, the Sega
 * driver: compiled natively from the decomp, the app closure).
 *
 *   ARAM   16 MiB beside the arena (not in it: ARAM is not main memory and no step reads it; the console's own
 *          address space for it starts at 0), bytes in the console's order, as the mixer reads them (nax_config.aram)
 *   AR/ARQ ARInit's allocator from 0x4000 (the SDK's reserved first 16 KiB), DMA as a copy at once
 *   AI     the DMA callback the AX library registers: the frame loop calls it once per 5 ms of game time
 *   DSP    the AX task: its init callback when it is added (the ucode has booted), mail to the mixer (nax_mail)
 *   CRI    the ADX middleware's server threads (main.dol's fn_8004E7D4..fn_8004E9A8, made by OSCreateThread and never
 *          run natively): their loops' bodies, once a field, in the order their priorities give them (app_cri_field)
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_report.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>

#include "app_core.h"
#include "app_rt.h"
#include "app_races.h"
#include "sim_image.h"
#include "sim_os.h"
#include "nax/nax.h"
#include "sim_arena.h"   /* sim_on_worker */
#include "app_launch.h"   /* app_at_end */
#include "app_music.h"    /* app_sound_said, Music On / Off */
#include "app_sound_records.h"   /* the sound's records and --sound-check (sound-3) */
#include "app_sound_render.h"    /* the sound renderer (sound-4) */
#include "app_sound_dir.h"       /* each voice's direction (spatial audio) */
#include "nax/render.h"
#include "nax/resample.h"
void app_worker_give_up(const char *why);   /* app_worker.cpp: a rollback worker's job ends here, never returns */
int app_worker_front(void);                 /* app_worker.cpp: this thread runs the replay's front edge's steps */
const uint8_t *app_worker_front_aram(void); /* ... and the race's ARAM for them */

#define ARAM_SIZE 0x01000000u
SIM_INST uint8_t *app_aram;
static SIM_INST uint32_t s_ar_next = 0x4000u;
#define AX_DSP_FLAG 0x801A6B14u   /* 1: the DSP is done, 2: the AI tick came first and waits for the DSP */

/* the race's ARAM: whole pages, zeroed, given back whole at its free (sim_os_pages: a race's big buffers never go
 * through the C library's heap, which kept them: mem-1) */
static void aram_open(void)
{
    if (!app_aram)
        app_aram = (uint8_t *)sim_os_pages(ARAM_SIZE);
}

/* The SDK's ARAM allocator (ar.c) is a stack: ARAlloc pushes a block, ARFree pops the last one. The blocks' lengths
 * are kept here (host memory, per instance) where the SDK keeps them in the caller's array (ARInit's stack, n). */
#define AR_BLOCKS 256u
static SIM_INST uint32_t s_ar_len[AR_BLOCKS], s_ar_blocks;
uint32_t ARInit(uintptr_t stack, uint32_t n)
{
    (void)stack, (void)n;
    aram_open();
    s_ar_next = 0x4000u;
    s_ar_blocks = 0;
    return s_ar_next;
}
uint32_t ARAlloc(uint32_t len)
{
    const uint32_t at = s_ar_next;
    s_ar_next += len;
    if (s_ar_next > ARAM_SIZE)
        app_fail("ARAlloc: 0x%X bytes more than ARAM holds", len);
    if (s_ar_blocks == AR_BLOCKS)
        app_fail("ARAlloc: more than %u blocks", AR_BLOCKS);
    s_ar_len[s_ar_blocks++] = len;
    return at;
}
/* ARFree(u32 *length): the last block freed; its length into *length when given; the stack's new top returned */
uint32_t ARFree(uintptr_t length)
{
    if (s_ar_blocks == 0)
        app_fail("ARFree: no block allocated");
    const uint32_t len = s_ar_len[--s_ar_blocks];
    if (app_ga(length))
        app_w32(app_ga(length), len);
    s_ar_next -= len;
    return s_ar_next;
}
uint32_t ARGetDMAStatus(void) { return 0; }
void ARQInit(void) { aram_open(); }

/* the request as a host pointer into the window: its low half is the guest address (the window is at a 4 GiB
 * boundary), so a callback the decomp declares with a u32 (fn_1_45890) and one with a pointer (fn_80065AD0) both
 * read it right */
typedef void (*arq_cb)(uintptr_t request);

/* ARQRequest: next, owner, type (0 main memory to ARAM, 1 ARAM to main memory), priority, source, dest, length,
 * callback */
void ARQPostRequest(uintptr_t req, uint32_t owner, uint32_t type, uint32_t prio, uint32_t src, uint32_t dst,
                    uint32_t len, uintptr_t callback)
{
    /* (the rollback worker's steps: ARAM is the console's, the game thread's race's; a job that asks it for bytes is
     * given up and its steps run on the game's thread: the start monitors' picture request in the countdown) */
    /* (the replay's front edge's steps, app_worker.cpp "The replay's front edge": they run the countdown too, and read
     * the start monitors' pictures from the race's ARAM as the game's thread had it at their start; nothing writes those
     * bytes while a race runs. A write to ARAM is the console's: given up) */
    const uint8_t *aram = app_aram;
    if (sim_on_worker) {
        aram = app_worker_front() ? app_worker_front_aram() : NULL;
        if (!aram || type != 1)
            app_worker_give_up("an ARAM request on W (the console's memory is the game thread's)");
    } else {
        aram_open();
        aram = app_aram;
    }
    const uint32_t r = app_ga(req);
    app_w32(r + 0x04, owner), app_w32(r + 0x08, type), app_w32(r + 0x0C, prio);
    app_w32(r + 0x10, src), app_w32(r + 0x14, dst), app_w32(r + 0x18, len);
    if (type == 0) {
        if ((dst & (ARAM_SIZE - 1)) + len > ARAM_SIZE || !sim_arena_has(src, len))
            app_fail("ARQ main memory 0x%08X -> ARAM 0x%X (0x%X bytes) out of range", src, dst, len);
        app_races_copy(app_aram + (dst & (ARAM_SIZE - 1)), app_g(src), len, "its ARAM copy");   /* (in parts: app_races.h) */
        snd_rec_aram(app_aram, dst & (ARAM_SIZE - 1), len);   /* (the sound's records: the write by list) */
    } else {
        if ((src & (ARAM_SIZE - 1)) + len > ARAM_SIZE || !sim_arena_has(dst, len))
            app_fail("ARQ ARAM 0x%X -> main memory 0x%08X (0x%X bytes) out of range", src, dst, len);
        if (sim_on_worker)
            memcpy(app_g(dst), aram + (src & (ARAM_SIZE - 1)), len);
        else
            app_races_copy(app_g(dst), aram + (src & (ARAM_SIZE - 1)), len, "its ARAM copy");
        gfx_mem_written(dst, len);   /* DMA into main memory: the GPU sees it with no flush */
    }
    sim_fn_any f = app_fn(callback);
    app_w32(r + 0x1C, f ? sim_fn_guest(f) : 0);
    if (f)
        ((arq_cb)f)((uintptr_t)app_g(r));
}

/* ---- AI ---- */
static SIM_INST sim_fn_any s_ai_cb;
static SIM_INST uint32_t s_ai_addr, s_ai_len;
void AIInit(uintptr_t stack) { (void)stack; }
void AIInitDMA(uint32_t addr, uint32_t len) { s_ai_addr = addr, s_ai_len = len; }
void AIStartDMA(void) {}
void AIStopDMA(void) {}
/* the disc's streamed audio (DTK) volume (the movie player sets it): the native program streams nothing that way */
void AISetStreamVolLeft(uint8_t v) { (void)v; }
void AISetStreamVolRight(uint8_t v) { (void)v; }
uintptr_t AIRegisterDMACallback(uintptr_t cb)
{
    const sim_fn_any old = s_ai_cb;
    s_ai_cb = app_fn(cb);
    if (app_verbose)
        app_say("AIRegisterDMACallback %p", (void *)cb);
    return (uintptr_t)old;
}
/* the audio interface's 5 ms tick: what the console's DMA-done interrupt runs (app_main.c's frame loop) */
static void dsp_resume(void);
static const nax_resample_table *s_lf_tab;   /* (a live fade's outgoing race under the renderer: lf_mix_dev, below) */
static SIM_INST nax_mixer *s_nax;     /* (the DSP: below) */
static int sound_ctl_wanted(void);    /* the game's DSP is the control step (below, after the device's state) */
void app_sound_tick(void)
{
    {   /* the game's DSP: the control step (the renderer makes what is heard), the exact mixer where a mix of the
         * game's own is wanted (sound_ctl_wanted); a change at a list's edge */
        const int ctl = sound_ctl_wanted();
        if (s_nax && nax_control(s_nax) != ctl) {
            nax_set_control(s_nax, ctl);
            if (!sim_on_worker)
                app_say("sound: the game's DSP is now %s", ctl ? "the control step (the voices' words exact, nothing mixed)"
                                                              : "the exact mixer");
        }
    }
    snd_rec_tick();   /* (the sound's records: the voices' sync flags before the AX frame's sync) */
    dsp_resume();
    /* the game registers its callback through main.dol's own AIRegisterDMACallback (fn_8001DF00, compiled from the
     * decomp: the word 0x801A69A4, which __AIDHandler calls), the SDK layer's name above only when called by it */
    const uint32_t cb = app_r32(0x801A69A4u);
    if (cb)
        ((void (*)(void))sim_fn_host(cb))();
    else if (s_ai_cb)
        ((void (*)(void))s_ai_cb)();
    snd_rnd_tick_end();   /* (the renderer: this list's record, with what the driver set for the next, to the device) */
    snd_fx_watch();       /* (a line when the game's aux effects change) */
}
uint32_t app_sound_ai_buffer(uint32_t *len)
{
    *len = s_ai_len;
    return s_ai_addr;
}

/* The AI's clock against the fields, the recomp's emulator's (Dolphin: SystemTimers' AudioDMACallback, DSP.cpp's
 * UpdateAudioDMA, AudioInterface.cpp's sample rate divisors, VideoInterface.cpp's field):
 *   - the audio DMA moves 32 bytes (8 stereo samples) every GetAudioDMACallbackPeriod CPU ticks: the CPU clock
 *     (486 MHz) x the AID sample rate divisor / (Mixer::FIXED_SAMPLE_RATE_DIVIDEND x 4 / 32). The GameCube's 32 kHz
 *     divisor is 1124 x 2 x 3 / 2 = 3372 of the dividend 108,000,000: 121,392 ticks, 108e6 / 3372 = 32028.47 Hz (the
 *     console's 32 kHz is a little fast, as its "48 kHz" is 48043 Hz);
 *   - UpdateAudioDMA raises the AID interrupt (the AX library's callback: the next 5 ms list) when a DMA's blocks are
 *     through: the game's AIInitDMA length / 32 (AX's 640 bytes: 20), every 2,427,840 ticks;
 *   - a field is VI's: 525 half lines (NTSC 480i, both fields) of HLW 429 samples, 2 x 486 MHz / 27 MHz = 36 ticks a
 *     sample: 8,108,100 ticks (59.94006 Hz).
 * So a field has 3.339638 AID interrupts (534.34 samples), as in the recomp; 200 a second against 59.94 fields was
 * 3.336667 (533.87): 32000 Hz, the race's sound falling behind its fields by 0.09%. The interrupts run at the field's
 * end, before the game thread goes on (app_frame); app_sound_cpu_ticks is the CPU time of the one running now. */
#define AI_CPU_CLOCK 486000000ull
#define AI_RATE_DIVIDEND 108000000ull                    /* Mixer::FIXED_SAMPLE_RATE_DIVIDEND (54000000 * 2) */
#define AI_DIVISOR_32K (1124ull * 2 * 3 / 2)              /* Get32KHzSampleRateDivisor, not a Wii */
#define AI_DMA_TICKS (AI_CPU_CLOCK * AI_DIVISOR_32K / (AI_RATE_DIVIDEND * 4 / 32))   /* 121392 */
#define VI_FIELD_TICKS (2ull * AI_CPU_CLOCK / 27000000ull * 429ull * 525ull)       /* 8108100 */
const double app_sound_rate = (double)AI_RATE_DIVIDEND / (double)AI_DIVISOR_32K;
static SIM_INST uint64_t s_field_end, s_ai_due, s_ai_now;
uint64_t app_sound_cpu_ticks(void) { return s_ai_now; }
void app_sound_field(void)
{
    snd_rnd_field();   /* (the renderer: this field's lists are one burst) */
    s_field_end += VI_FIELD_TICKS;
    const uint64_t blocks = s_ai_len >= 32 ? s_ai_len / 32 : NAX_FRAME_SAMPLES * 4 / 32;
    if (!s_ai_due)
        s_ai_due = AI_DMA_TICKS * blocks;
    /* each interrupt reads the clock at its own time, as the console's callback does (the time base is the CPU clock
     * / 12): the sound driver's milliseconds a list (fn_80067974: its timers, envelopes and sequences) come from the
     * difference of two reads, which with the field's end for all of a field's lists were 17 ms, 0 and 0 (1.9% fast,
     * the final lap's music switch a second early on m102) */
    const uint64_t end = app_time();
    while (s_ai_due <= s_field_end) {
        s_ai_now = s_ai_due;
        app_time_at_interrupt(end - (s_field_end - s_ai_now) / (AI_CPU_CLOCK / APP_TIMER_HZ));
        app_sound_tick();
        s_ai_due += AI_DMA_TICKS * blocks;
    }
    app_time_at_interrupt(0);
}

/* ---- DSP: the AX ucode is the native mixer (port/native/audio, nax) ----
 * The game's AX library (main.dol, compiled from the decomp) sends each 5 ms command list as two mails
 * (0xBABE0000|words, then the list's address: fn_80021930); nax runs the list at the second mail, reading the voices'
 * parameter blocks from main memory and their samples from ARAM, and writes the PBs back. The DSP is free again at
 * once: the AX task's resume callback (DSPTaskInfo +0x2C, fn_80021B2C) runs at the next AI tick, before the AI's own
 * callback (fn_80021AB8), as the console's DSP finishes a list well inside its 5 ms; and when the AX library waits
 * for the DSP (its flag 0x801A6B14 = 2, DSPAssertTask) the same resume starts the next frame. */
#include "nax/nax.h"
#define DSP_CURR_TASK 0x801A6BBCu /* __DSP_curr_task: DSPAssertTask (fn_80028E88) compares with it */
typedef void (*dsp_cb)(void *task);
static SIM_INST nax_mixer *s_nax;
static SIM_INST uint32_t s_dsp_task;
static SIM_INST int s_dsp_list_done;
static void sound_out(const int16_t *lr, int frames);

static uint8_t *nax_map(void *user, uint32_t addr, uint32_t size)
{
    (void)user;
    return sim_arena_has(addr, size) ? app_g(addr) : NULL;
}

/* SOUND_PB_LOG=1 (a measuring tool): each running looped PCM16 voice's level (VE and the main mix, Q15) when it
 * changes, the frame's ADX streams among them: what the game's chain makes of a BGM track's output volume (the
 * Garage's Feather and the demo's picked track are mixed at the same level, hm_level) */
static void pb_log(void *user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS], int after)
{
    (void)user;
    enum { SLOTS = 32 };
    static struct { uint32_t addr; uint16_t ve, l, r; } seen[SLOTS];
    static int n_logged;
    if (after || pb[NAX_PB_RUNNING] != 1 || pb[NAX_PB_FORMAT] != 0x0A || !pb[NAX_PB_LOOPING] || n_logged > 400)
        return;
    const uint16_t ve = pb[NAX_PB_VE], l = pb[NAX_PB_MIXER], r = pb[NAX_PB_MIXER + 2];
    int k = 0;
    while (k < SLOTS && seen[k].addr && seen[k].addr != pb_addr)
        k++;
    if (k == SLOTS || (seen[k].addr == pb_addr && seen[k].ve == ve && seen[k].l == l && seen[k].r == r))
        return;
    seen[k].addr = pb_addr, seen[k].ve = ve, seen[k].l = l, seen[k].r = r;
    n_logged++;
    app_say("sound: voice %08X PCM16 looped: VE %u, main L %u R %u (Q15), mixer control %04X, %.1f dB L, %.1f dB R",
            pb_addr, ve, l, r, pb[NAX_PB_MIXER_CONTROL], 20.0 * log10((double)ve * l / 32768.0 / 32768.0 + 1e-12),
            20.0 * log10((double)ve * r / 32768.0 / 32768.0 + 1e-12));
}

/* FZGX_AXLOG=FILE (a measuring tool): the recomp's voice log (its Dolphin fork's AX.cpp, debug.voiceLog), written the
 * same way: before each list is mixed, every PB it visits as the DSP reads it, [u32 frame][u64 ticks][u32 pb address]
 * [u32 size = 244][the PB: 122 host-order words]; the frame counts the lists by their first PB, the ticks are the AI
 * interrupt's CPU time (app_sound_cpu_ticks). port/native/audio/tools/axlog.h reads it. */
static FILE *s_axlog;
static void ax_log(uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS])
{
    static uint32_t frame, first_pb;
    if (!first_pb)
        first_pb = pb_addr;
    if (pb_addr == first_pb)
        ++frame;
    const uint64_t ticks = app_sound_cpu_ticks();
    const uint32_t size = NAX_PB_WORDS * 2;
    fwrite(&frame, 4, 1, s_axlog);
    fwrite(&ticks, 8, 1, s_axlog);
    fwrite(&pb_addr, 4, 1, s_axlog);
    fwrite(&size, 4, 1, s_axlog);
    fwrite(pb, 2, NAX_PB_WORDS, s_axlog);
}
static void pb_hooks(void *user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS], int after)
{
    if (s_axlog && !after)
        ax_log(pb_addr, pb);
    if (user)
        pb_log(user, pb_addr, pb, after);
}

/* ---- the race's sounds under the menus (app_sound_race_sounds; menu.c, menu_race_sounds) ----
 * The owner (2026-11-15): the menu's demo race plays its music and none of its race sounds (engines, ride, hits, the
 * announcer) until the player drives it. GX's own title demo has none (the recomp's title: the music alone, the rest
 * at -45 dBFS). Here, as the replay's sound gate and the Garage's Feather do it, the game is not touched: its sound
 * runs as ever and the mixer hears less of every voice but the music's (nax_voice_gain: the buses get less, the PBs
 * written back are the same). The music's voices are the game's two ADX players' (sound.c's handles, main.rel .bss
 * 0x6EAD0): each player's AXRNA (ADXT +0x0C) streams each channel through a buffer in ARAM (+0x18, the channels'
 * addresses; +0x20 its size; +3 the channels), and a voice of the music plays inside it (axrna_update_play reads the
 * voice's current address against the same words). The gate fades over RACE_SOUNDS_LISTS command lists either way;
 * open (the default, every race but the menu's demo) it is the console's mix to the bit.
 * The same gate while the race stands (app_sound_race_stands, app_step.c: a practice's pause, scrub and resume
 * countdown, Solo's race being a practice; a mode's pause), faded over STAND_LISTS (the recomp's replay gate's 100 ms,
 * fzgx/sound_gate.h). The game's own pause does this with its sound library (fn_1_36B10 at Start: fn_1_A0C68 sends the
 * stop commands 0xA6000000 and 0xA5100000 to every channel, 0xA0000300 to 1..3 and 0xA0000400; the ADX music is not
 * paused), and its step's sound task stands with the step. A standing race of ours runs a step again each frame
 * silently (practice_session.cpp ShowMoment) or none (a mode's), so its voices held their last mix: the engines one
 * note under the pause. Here they are let down and the music plays on, as in the game; nothing of the game is touched
 * (the voices run on unheard, so the resume finds them where the race left them). */
#define RACE_SOUNDS_LISTS 50          /* 5 ms lists: a quarter of a second */
#define STAND_LISTS 20                /* 100 ms */
#define RACE_SOUNDS_HANDLES SIM_BSS(0x6EAD0)
static int s_rs_heard = 1;            /* asked */
static int s_rs_stands;               /* the race stands (app_sound_race_stands) */
void app_sound_race_stands(int stands) { __atomic_store_n(&s_rs_stands, stands != 0, __ATOMIC_RELAXED); }
/* (the two words are the menu's, read by every race's sound list: a view's on its runner too, DESIGN.md piece B) */
#define RS_HEARD __atomic_load_n(&s_rs_heard, __ATOMIC_RELAXED)
#define RS_STANDS __atomic_load_n(&s_rs_stands, __ATOMIC_RELAXED)
static SIM_INST int32_t s_rs_gain = 32768;     /* the race sounds' level now (Q15) */
static SIM_INST uint64_t s_rs_list = ~0ull;
static SIM_INST struct { uint32_t lo, hi; } s_rs_music[4];
static SIM_INST int s_rs_buffers, s_rs_matched, s_rs_said = -1;
/* The player's mix (Options > SOUND, app_sound_set_mix): Music Volume and Sound Effects Volume, 0 to 100, linear as
 * Master Volume's gain is (the stream's, app_sound_set_volume). The game's voices get them here, by the same split as
 * the menus' gate: the music's voices (the ADX players' buffers) the music's, every other voice (the Sega driver's:
 * engines, hits, the announcer, the menus' sounds) the effects', with the gate over it; the host's own players (the
 * Garage's Feather, the demo's track, the playlists: hm_* below) the music's. Each ramps over MIX_LISTS command lists
 * so a slider's step never clicks. Only the buses hear it: the PBs written back are the game's, so at 100 and 100 the
 * mix is the console's to the bit and at any level no race's state changes (audio is presentation). */
#define MIX_LISTS 10                  /* 50 ms */
static int s_mix_music = 100, s_mix_effects = 100;
/* Music On / Off (settings.json "music"; Options' Music, the pause menu's MUSIC, the replay viewer's Music, the M key:
 * app_menu.c app_music_set): off is Music Volume 0 where the music's two gains take it (the game's music voices'
 * s_mx_music below, the host's players' hm_volume_step), ramped the same 50 ms, so no edge clicks. Nothing else
 * changes: every music player runs on unheard (the game's two ADX players, the host's decks, Feather, the preview), so
 * turning it on again finds each track where it would be. Music Volume itself is kept, so On gives it back. */
static int s_music_on = 1;
static int music_mix(void) { return __atomic_load_n(&s_music_on, __ATOMIC_RELAXED) ? s_mix_music : 0; }
void app_sound_set_music(int on)
{
    on = on != 0;
    if (on != __atomic_load_n(&s_music_on, __ATOMIC_RELAXED))
        app_say("sound: the music %s (Music Volume %d kept)", on ? "on" : "off", s_mix_music);
    __atomic_store_n(&s_music_on, on, __ATOMIC_RELAXED);
}
int app_sound_music_on(void) { return __atomic_load_n(&s_music_on, __ATOMIC_RELAXED); }
static SIM_INST int32_t s_mx_music = 32768, s_mx_effects = 32768;   /* (Q15, ramped) */
static int32_t mix_q15(int v) { return v <= 0 ? 0 : v >= 100 ? 32768 : (int32_t)(v * 32768 / 100); }
static int32_t mix_ramp(int32_t now, int32_t to)
{
    const int32_t step = (32768 + MIX_LISTS - 1) / MIX_LISTS;
    return now < to ? (now + step > to ? to : now + step) : (now - step < to ? to : now - step);
}
/* The game's own music left out while the host's music engine plays a race's (app_music.c: the course's music chosen by
 * the player): its music voices turned down to `to` over `seconds`, its music still running as ever (the race's state
 * the same). Only the mixer hears it, as the mix above. */
static float s_gm_to = 1.0f, s_gm_step = 1.0f;   /* (the target, and a list's step) */
static SIM_INST int32_t s_gm = 32768;
void app_sound_game_music(float to, double seconds)
{
    to = to < 0 ? 0 : to > 1 ? 1 : to;
    if (to == s_gm_to)
        return;
    s_gm_to = to;
    s_gm_step = seconds > 0 ? (float)(1.0 / (seconds * 200.0)) : 1.0f;
}
void app_sound_set_mix(int music, int effects)
{
    music = music < 0 ? 0 : music > 100 ? 100 : music;
    effects = effects < 0 ? 0 : effects > 100 ? 100 : effects;
    if (music != s_mix_music || effects != s_mix_effects)
        app_say("sound: the mix: music %d, sound effects %d", music, effects);
    s_mix_music = music, s_mix_effects = effects;
}
void app_sound_race_sounds(int heard)
{
    static int asked;
    __atomic_store_n(&s_rs_heard, heard != 0, __ATOMIC_RELAXED);
    if (!asked++)
        s_rs_gain = heard ? 32768 : 0;   /* the first word (the menu's start) at once: no fade at the program's start */
}

/* The music's continuity, heard without ears (always measured; APP_MUSIC_LOG=1, a test's, also says it: app_music.c
 * logs what starts). Each command list (5 ms) the first music voice's play position (its PB's current address, in its
 * ADX buffer in ARAM) is taken; its advance from the list before, round the buffer, is the music going on. Once a
 * second (200 lists) the log says the advance, the lists with none (stalls: the music stood still) and those with a
 * jump (more than three times the mean and 64: the music put somewhere else, as a restore of the sound system's memory
 * did), and how many other voices ran (the sound effects: a voice left running after a rewind shows as a count that
 * stays up). The sums since the start (played, stalls_all, jumps_all) are the driver's state's (app_sound_said): music
 * turned off and on again mid-race plays on where it would be. It reads the PBs the mixer is given; nothing is
 * written, and every gain stays as it was (32768 with the mix full: the console's mix to the bit). */
static int s_ml = -1;
static SIM_INST struct {
    int have, seen;                     /* a position taken last list / this list */
    uint32_t prev, now, size;
    uint64_t lists, adv_all, lists_all;
    uint64_t played;                    /* (since the start: the advance of every list with no jump) */
    uint32_t stalls_all, jumps_all;     /* (since the start) */
    uint32_t adv, stalls, jumps, others, others_most, others_sum, n;
    int st, track;                      /* the game's music player 0: its ADXT state, the track word */
} s_mlg = {.st = -2, .track = -1};
static int music_log_on(void)
{
    if (s_ml < 0)
        s_ml = getenv("APP_MUSIC_LOG") != NULL;
    return s_ml;
}
static void music_log_list(void)
{
    if (s_mlg.seen && s_mlg.have && s_mlg.size) {
        const uint32_t d = (s_mlg.now - s_mlg.prev + s_mlg.size) % s_mlg.size;
        const double mean = s_mlg.lists_all > 50 ? (double)s_mlg.adv_all / (double)s_mlg.lists_all : 0;
        if (d == 0)
            s_mlg.stalls++, s_mlg.stalls_all++;
        else if (mean > 0 && d > 3 * mean + 64)
            s_mlg.jumps++, s_mlg.jumps_all++;
        else
            s_mlg.adv_all += d, s_mlg.lists_all++, s_mlg.played += d;
        s_mlg.adv += d;
    }
    s_mlg.have = s_mlg.seen, s_mlg.prev = s_mlg.now, s_mlg.seen = 0;
    {   /* the music's player: its state (3 playing) and the track the game started last; a change is said at once */
        const uint32_t hs = app_r32(RACE_SOUNDS_HANDLES), h = hs ? app_r32(hs) : 0;
        const int st = h >= 0x80000000u && h < 0x81800000u ? (int8_t)*app_g(h + 1u) : -1;
        const int track = *app_g(SIM_BSS(0x6EAC4));   /* (sound.c's music word +0x10: the track started last) */
        if ((st != s_mlg.st || track != s_mlg.track) && music_log_on())
            app_say("music: log: list %llu: the game's music player: state %d (3 playing), track word %d", (unsigned long long)s_mlg.lists, st, track);
        s_mlg.st = st, s_mlg.track = track;
    }
    s_mlg.others_sum += s_mlg.others, s_mlg.others_most = s_mlg.others > s_mlg.others_most ? s_mlg.others : s_mlg.others_most;
    s_mlg.others = 0;
    if (++s_mlg.n >= 200) {
        if (music_log_on())
            app_say("music: log: list %llu: the music's voice advanced %u over %u lists (mean %.0f a list), stalls %u, jumps %u; "
                "other voices running %.1f a list, %u at most",
                (unsigned long long)s_mlg.lists, s_mlg.adv, s_mlg.n,
                s_mlg.lists_all ? (double)s_mlg.adv_all / (double)s_mlg.lists_all : 0.0, s_mlg.stalls, s_mlg.jumps,
                (double)s_mlg.others_sum / s_mlg.n, s_mlg.others_most);
        s_mlg.adv = s_mlg.stalls = s_mlg.jumps = s_mlg.others_most = s_mlg.others_sum = s_mlg.n = 0;
    }
    s_mlg.lists++;
}

/* (a race's first list: its levels start where the mix wants them, not at full: each race has its own copies of
 * these (SIM_INST), made at full, and the ramps took 50 ms to bring the music down with Music off (a burst of the
 * course's music at every race's start and at the program's start, -24 dBFS: crackle-1, 2026-12-08), 250 ms to shut
 * a new menu race's sounds under the menus; Music Volume and Sound Effects Volume under 100 the same. Nothing of that
 * race was heard before its first list: no step) */
static SIM_INST int s_rs_begun;
static void race_sounds_list(void)
{
    const int heard = RS_HEARD;
    const int lists = heard ? STAND_LISTS : RACE_SOUNDS_LISTS;   /* (heard under the menu: a stand's fade) */
    const int32_t target = heard && !RS_STANDS ? 32768 : 0, step = (32768 + lists - 1) / lists;
    if (!s_rs_begun) {
        s_rs_begun = 1;
        s_rs_gain = target;
        s_mx_music = mix_q15(music_mix()), s_mx_effects = mix_q15(s_mix_effects);
        /* (s_gm, the host music engine's own, is left as it was: a race's own music starts full and the engine takes
         * it over with its crossfade, app_music.c) */
    }
    s_rs_gain = s_rs_gain < target ? (s_rs_gain + step > target ? target : s_rs_gain + step)
                                   : (s_rs_gain - step < target ? target : s_rs_gain - step);
    const int state = s_rs_gain == 32768 ? 1 : s_rs_gain == 0 ? 0 : -1;
    if (state >= 0 && state != s_rs_said) {
        s_rs_said = state;
        app_say("sound: the race's sounds %s (%d music voices in the last list, %d ADX buffers)",
                state ? "heard" : heard ? "off: the race stands" : "off under the menus", s_rs_matched, s_rs_buffers);
    }
    s_rs_matched = 0, s_rs_buffers = 0;
    s_mx_music = mix_ramp(s_mx_music, mix_q15(music_mix()));
    s_mx_effects = mix_ramp(s_mx_effects, mix_q15(s_mix_effects));
    {
        const int32_t to = (int32_t)(s_gm_to * 32768.0f), step = (int32_t)(s_gm_step * 32768.0f) + 1;
        s_gm = s_gm < to ? (s_gm + step > to ? to : s_gm + step) : (s_gm - step < to ? to : s_gm - step);
    }
    music_log_list();
    const uint32_t handles = app_r32(RACE_SOUNDS_HANDLES);
    for (uint32_t k = 0; handles && k < 2; k++) {
        const uint32_t h = app_r32(handles + 4u * k), rna = h ? app_r32(h + 0x0Cu) : 0;
        const int channels = rna ? (int8_t)*app_g(rna + 3u) : 0;
        for (int c = 0; c < channels && c < 2 && s_rs_buffers < 4; c++) {
            const uint32_t at = app_r32(rna + 0x18u + 4u * (uint32_t)c);
            s_rs_music[s_rs_buffers].lo = at, s_rs_music[s_rs_buffers].hi = at + app_r32(rna + 0x20u);
            s_rs_buffers++;
        }
    }
}

static int32_t race_sounds_gain(void *user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS])
{
    (void)user, (void)pb_addr;
    const uint64_t lists = nax_get_stats(s_nax)->lists;
    if (lists != s_rs_list)
        s_rs_list = lists, race_sounds_list();
    const int full = s_rs_gain == 32768 && s_mx_music == 32768 && s_mx_effects == 32768 && s_gm == 32768;
    if (pb[NAX_PB_RUNNING] != 1)
        return 32768;
    const uint32_t cur = ((uint32_t)pb[NAX_PB_CUR_HI] << 16) | pb[NAX_PB_CUR_HI + 1];
    for (int i = 0; i < s_rs_buffers; i++)
        if (cur >= s_rs_music[i].lo && cur <= s_rs_music[i].hi) {
            if (i == 0 && !s_mlg.seen)   /* (the continuity: the first buffer's voice, its position this list) */
                s_mlg.seen = 1, s_mlg.now = cur - s_rs_music[0].lo, s_mlg.size = s_rs_music[0].hi - s_rs_music[0].lo;
            s_rs_matched++;
            return full ? 32768 : (int32_t)(((int64_t)s_mx_music * s_gm) >> 15);
        }
    s_mlg.others++;
    return full ? 32768 : (int32_t)(((int64_t)s_rs_gain * s_mx_effects) >> 15);
}

/* --ax-record FILE (a test tool, licence clean-up axrec-1): everything the mixer is given and gives back, list by
 * list, so that any mixer can be run on exactly the game's inputs with nothing rebuilt from the disc. Records (all
 * words little-endian): [u32 tag][u32 list][u32 addr or value][u32 length][length bytes]. Tags: 'ARAM' the whole
 * audio memory before the first list; 'ARAW' a range of it the game changed since the list before (found by
 * comparison, before this list's first mail); 'MAIL' a mail to the mixer (the value in addr); 'MRIN' main memory as
 * the mixer first maps it in this list (console byte order); 'GAIN' the voice gain asked for the PB at addr when not
 * 32768 (int32); 'MOUT' every range of this list as it is after the list; 'OUT ' the output frame (160 left/right
 * int16, host order); 'LEND' the list's end. The file starts with "AXREC1\0\0", u32 version 1, u32 audio memory size.
 * The format and its use: fzgx-docs agent_docs/licence-clean/ax/TESTPLAN-ax.md. Only the race that is heard. */
static FILE *s_rec;
static const char *s_rec_path;
static uint8_t *s_rec_aram;               /* the audio memory as the last list saw it */
static uint32_t s_rec_list, s_rec_in;     /* the list's number; 1: its first mail was recorded */
enum { REC_RANGES = 1024 };
static struct { uint32_t lo, hi; } s_rec_r[REC_RANGES];   /* this list's main-memory ranges recorded (sorted, apart) */
static int s_rec_n, s_rec_full_said;
int app_sound_ax_record(const char *path) { s_rec_path = path; return 0; }
static void rec_put(uint32_t tag, uint32_t a, uint32_t len, const void *bytes)
{
    const uint32_t h[4] = {tag, s_rec_list, a, len};
    fwrite(h, 4, 4, s_rec);
    if (len)
        fwrite(bytes, 1, len, s_rec);
}
#define REC_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
static void rec_close(void)
{
    if (s_rec)
        fclose(s_rec);
    s_rec = NULL;
}
/* the audio memory's changes since the list before, before this list's first mail */
static void rec_list_begin(void)
{
    if (s_rec_in)
        return;
    s_rec_in = 1, s_rec_n = 0;
    if (!s_rec_aram) {
        s_rec_aram = (uint8_t *)malloc(ARAM_SIZE);
        if (!s_rec_aram)
            app_fail("--ax-record: no memory for the audio memory's copy");
        memcpy(s_rec_aram, app_aram, ARAM_SIZE);
        rec_put(REC_TAG('A', 'R', 'A', 'M'), 0, ARAM_SIZE, app_aram);
        return;
    }
    for (uint32_t b = 0; b < ARAM_SIZE; b += 4096) {
        if (!memcmp(s_rec_aram + b, app_aram + b, 4096))
            continue;
        uint32_t lo = b, hi = b + 4096;
        while (s_rec_aram[lo] == app_aram[lo])
            lo++;
        while (s_rec_aram[hi - 1] == app_aram[hi - 1])
            hi--;
        rec_put(REC_TAG('A', 'R', 'A', 'W'), lo, hi - lo, app_aram + lo);
        memcpy(s_rec_aram + lo, app_aram + lo, hi - lo);
    }
}
/* a main-memory range the mixer maps: the parts not yet recorded in this list, as they are now (its input) */
static void rec_map(uint32_t addr, uint32_t size)
{
    uint32_t at = addr;
    const uint32_t end = addr + size;
    int i = 0;
    while (at < end) {
        while (i < s_rec_n && s_rec_r[i].hi <= at)
            i++;
        const uint32_t gap_end = i < s_rec_n && s_rec_r[i].lo < end ? s_rec_r[i].lo : end;
        if (gap_end > at) {
            if (s_rec_n == REC_RANGES) {
                if (!s_rec_full_said++)
                    app_say("sound: --ax-record: more than %d ranges in list %u: the file is incomplete", REC_RANGES, s_rec_list);
                return;
            }
            rec_put(REC_TAG('M', 'R', 'I', 'N'), at, gap_end - at, app_g(at));
            memmove(&s_rec_r[i + 1], &s_rec_r[i], (size_t)(s_rec_n - i) * sizeof s_rec_r[0]);
            s_rec_r[i].lo = at, s_rec_r[i].hi = gap_end, s_rec_n++;
            i++;
        }
        at = i < s_rec_n && s_rec_r[i].lo < end ? s_rec_r[i].hi : end;
    }
}
/* the list has run: every range as it is now (the PBs written back, the aux buffers, the output), and the output */
static void rec_list_end(void)
{
    for (int i = 0; i < s_rec_n; i++)
        rec_put(REC_TAG('M', 'O', 'U', 'T'), s_rec_r[i].lo, s_rec_r[i].hi - s_rec_r[i].lo, app_g(s_rec_r[i].lo));
    rec_put(REC_TAG('O', 'U', 'T', ' '), 0, NAX_FRAME_SAMPLES * 4, nax_output(s_nax));
    rec_put(REC_TAG('L', 'E', 'N', 'D'), 0, 0, NULL);
    s_rec_in = 0, s_rec_list++;
}
static int rec_on(void) { return s_rec && !app_race_background && !sim_on_worker; }
static uint8_t *rec_bus_map(void *user, uint32_t addr, uint32_t size)
{
    uint8_t *p = nax_map(user, addr, size);
    if (p && rec_on())
        rec_map(addr, size);
    return p;
}
static int32_t rec_gain(void *user, uint32_t pb_addr, const uint16_t pb[NAX_PB_WORDS])
{
    const int32_t g = race_sounds_gain(user, pb_addr, pb);
    if (g != 32768 && rec_on())
        rec_put(REC_TAG('G', 'A', 'I', 'N'), pb_addr, 4, &g);
    return g;
}
/* every mail to the mixer goes here */
static int rec_mail(uint32_t m)
{
    if (!rec_on())
        return nax_mail(s_nax, m);
    rec_list_begin();
    rec_put(REC_TAG('M', 'A', 'I', 'L'), m, 0, NULL);
    const int ran = nax_mail(s_nax, m);
    if (ran)
        rec_list_end();
    return ran;
}

/* the mixer's own lines (a feature the game never uses reached it) into the run log */
static void nax_said(void *user, const char *line)
{
    (void)user;
    app_say("sound: the mixer: %s", line);
}
void DSPInit(void)
{
    aram_open();
    if (s_nax)
        return;
    nax_config c;
    memset(&c, 0, sizeof c);
    c.bus.map = nax_map;
    if (s_rec_path && !s_rec && !app_race_background) {
        static const char magic[8] = "AXREC1\0";
        const uint32_t v[2] = {1, ARAM_SIZE};
        if (!(s_rec = fopen(s_rec_path, "wb")))
            app_fail("--ax-record: %s cannot be written", s_rec_path);
        setvbuf(s_rec, NULL, _IOFBF, 1u << 22);
        fwrite(magic, 1, 8, s_rec);
        fwrite(v, 4, 2, s_rec);
        app_at_end(rec_close);
        app_say("sound: --ax-record: the mixer's inputs and outputs to %s", s_rec_path);
    }
    if (s_rec)
        c.bus.map = rec_bus_map;
    c.bus.host_order = 0;                 /* main memory in the console's byte order */
    c.aram = app_aram;
    c.aram_size = ARAM_SIZE;
    const char *axlog = getenv("FZGX_AXLOG");
    if (axlog && *axlog && !(s_axlog = fopen(axlog, "wb")))
        app_say("sound: FZGX_AXLOG %s cannot be written", axlog);
    if (getenv("SOUND_PB_LOG") || s_axlog) {
        c.pb_hook = pb_hooks;
        c.hook_user = getenv("SOUND_PB_LOG") ? (void *)1 : NULL;
    }
    c.voice_gain = s_rec ? rec_gain : race_sounds_gain;   /* the race's sounds under the menus (open: every voice in full) */
    c.say = nax_said;                     /* "unsupported: ..." once per kind; counts in nax_get_stats */
    s_nax = nax_create(&c);
    if (!s_nax)
        app_fail("DSPInit: the native mixer did not start");
    snd_rnd_gain = race_sounds_gain;   /* (the renderer asks each running voice's gain: the control step mixes nothing) */
    if (sound_ctl_wanted()) {
        nax_set_control(s_nax, 1);
        if (!sim_on_worker)
            app_say("sound: the game's DSP is the control step from its start (the voices' words exact, nothing mixed)");
    }   /* (--sound-check control, the renderer: the control step) */
    if (app_sound_check)
        app_say("sound: --sound-check %s: %s", app_sound_check == 1 ? "records" : "control", app_sound_check == 1
                ? "a second exact mixer from the records alone, compared with the game's list by list"
                : "the game's mixer is the control step; the sound heard is a second exact mixer's, from the records");
}
void DSPAddTask(uintptr_t task)
{
    DSPInit();
    const uint32_t t = app_ga(task), cb = app_r32(t + 0x28);
    s_dsp_task = t;
    app_w32(DSP_CURR_TASK, t);
    if (app_verbose)
        app_say("DSPAddTask 0x%08X: init 0x%08X, resume 0x%08X (the AX ucode: the native mixer)", t, cb, app_r32(t + 0x2C));
    /* DSPTaskInfo +0x28 init_cb: the ucode has booted and sent its first mail */
    if (cb)
        ((dsp_cb)sim_fn_host(cb))(app_g(t));
}
uint32_t DSPCheckMailToDSP(void) { return 0; }   /* the mail is taken at once */
#include "sim_step.h"   /* (render1-vk41: sim_split_tsc) */
extern int app_split_timing;              /* app_main.c: APP_FRAME_TIMES's game split is on */
extern uint64_t app_split_nax_ticks;      /* ... and its mixer's column: the AX lists nax runs (and their output's push) */
static SIM_INST uint32_t s_mail_bytes;   /* the BABE mail's length (the next mail is the list's address) */
void DSPSendMailToDSP(uintptr_t mail)
{
    const uint64_t t0 = app_split_timing && !sim_on_worker ? sim_split_tsc() : 0;
    if (s_mail_bytes && s_nax)
        snd_rec_before((uint32_t)mail | 0x80000000u, s_mail_bytes / 2);   /* (the sound's records: before the DSP) */
    s_mail_bytes = ((uint32_t)mail >> 16) == 0xBABE ? ((uint32_t)mail & 0xFFFF) : 0;
    if (s_nax && rec_mail((uint32_t)mail)) {
        s_dsp_list_done = 1;
        snd_rec_after(s_nax, race_sounds_gain);
        snd_fx_check_list();   /* (--sound-fx-check: the game's effects against ours) */
        const int16_t *heard = snd_rec_output();   /* (--sound-check control: the records' mixer's frame) */
        sound_out(heard ? heard : nax_output(s_nax), NAX_FRAME_SAMPLES);
    }
    if (t0)
        app_split_nax_ticks += sim_split_tsc() - t0;
}
static void dsp_resume(void)
{
    if (!s_dsp_task || !(s_dsp_list_done || app_r32(AX_DSP_FLAG) == 2))
        return;
    if (s_dsp_list_done && s_nax)
        rec_mail(0xCDD10003u);  /* the DSP library's mail that resumes the task (__DSPHandler's, natively here) */
    s_dsp_list_done = 0;
    const uint32_t cb = app_r32(s_dsp_task + 0x2C);
    if (cb)
        ((dsp_cb)sim_fn_host(cb))(app_g(s_dsp_task));
}
uint64_t app_sound_lists(void) { return s_nax ? nax_get_stats(s_nax)->lists : 0; }

/* ---- the sound's way out: a WAV file (--wav, tests) and the speakers (SDL3's audio stream, from the SDL that
 * aurora-present carries: one SDL in the program) ---- */
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <time.h>
#endif
static FILE *s_wav;
static uint64_t s_wav_frames;
static uint32_t s_wav_rate;          /* the WAV's rate: the renderer's (48,000 Hz), or the game's lists' (32,028 Hz) */
static int s_wav_rnd = -1;           /* the WAV is the renderer's (its own could not start: the lists'): -1 not decided */
static void wav_put(const int16_t *lr, int frames)
{
    if (s_wav) {
        fwrite(lr, 4, (size_t)frames, s_wav);
        s_wav_frames += (uint64_t)frames;
    }
}
/* the WAV is written by the renderer (its own, on the game's thread, list by list: app_sound_render.c snd_rnd_wav) */
static int wav_by_renderer(void)
{
    if (s_wav_rnd < 0 && s_wav) {
        s_wav_rnd = snd_rnd_wav(48000.0, wav_put) == 0;
        if (s_wav_rnd)
            s_wav_rate = 48000;
        app_say("sound: --wav: %s", s_wav_rnd ? "what the renderer plays (its own, list by list, 48 kHz)"
                                              : "the game's lists (32,028 Hz)");
    }
    return s_wav_rnd > 0;
}
static void wav_header(uint32_t frames)
{
    const uint32_t data = frames * 4u;
    uint8_t h[44];
    memcpy(h, "RIFF", 4);
#define LE32(o, x) (h[o] = (uint8_t)(x), h[o + 1] = (uint8_t)((x) >> 8), h[o + 2] = (uint8_t)((x) >> 16), h[o + 3] = (uint8_t)((x) >> 24))
#define LE16(o, x) (h[o] = (uint8_t)(x), h[o + 1] = (uint8_t)((x) >> 8))
    LE32(4, 36u + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    LE32(16, 16u);
    LE16(20, 1u);
    LE16(22, 2u);
    const uint32_t rate = s_wav_rate ? s_wav_rate : (uint32_t)(AI_RATE_DIVIDEND / AI_DIVISOR_32K);   /* (32028) */
    LE32(24, rate);
    LE32(28, rate * 4u);
    LE16(32, 4u);
    LE16(34, 16u);
    memcpy(h + 36, "data", 4);
    LE32(40, data);
    fseek(s_wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, s_wav);
    fseek(s_wav, 0, SEEK_END);
}
static void wav_close(void)
{
    if (!s_wav)
        return;
    wav_header((uint32_t)s_wav_frames);
    fclose(s_wav);
    s_wav = NULL;
    if (app_verbose)
        app_say("sound: %llu frames of %u Hz stereo written (%.1f s, %llu command lists)", (unsigned long long)s_wav_frames,
                s_wav_rate ? s_wav_rate : 32028u, (double)s_wav_frames / (s_wav_rate ? (double)s_wav_rate : app_sound_rate),
                (unsigned long long)app_sound_lists());
}
int app_sound_wav(const char *path)
{
    s_wav = fopen(path, "wb");
    if (!s_wav)
        return -1;
    wav_header(0);
    app_at_end(wav_close);
    return 0;
}

/* SDL3 by name: SDL_AudioSpec is { SDL_AudioFormat format; int channels; int freq; }, SDL_AUDIO_S16 the host's
 * order (0x8010 little-endian), the default playback device 0xFFFFFFFF, SDL_INIT_AUDIO 0x10 */
typedef struct { int format, channels, freq; } app_sdl_spec;
static struct {
    int tried;
    void *stream;
    int (SIM_HOSTCALL *put)(void *, const void *, int);
    int (SIM_HOSTCALL *resume)(void *);     /* SDL_ResumeAudioStreamDevice */
    int (SIM_HOSTCALL *pause)(void *);      /* SDL_PauseAudioStreamDevice */
    void (SIM_HOSTCALL *destroy)(void *);   /* SDL_DestroyAudioStream */
    void *(SIM_HOSTCALL *open)(uint32_t, const app_sdl_spec *, void *, void *);   /* SDL_OpenAudioDeviceStream */
    const char *(SIM_HOSTCALL *err)(void);
    const char *(SIM_HOSTCALL *driver_now)(void);
    uint32_t (SIM_HOSTCALL *device_of)(void *);
    _Bool (SIM_HOSTCALL *format_of)(uint32_t, app_sdl_spec *, int *);
    const char *(SIM_HOSTCALL *name_of)(uint32_t);
    _Bool (SIM_HOSTCALL *set_hint)(const char *, const char *);
    _Bool (SIM_HOSTCALL *reset_hint)(const char *);
    const char *drivers;                    /* SDL's audio drivers here, for the log */
} s_sdl;
/* ---- the device's period (sound-2, 2026-12-06; the renderer since the cut-over: handbook/app.md "The sound renderer") ----
 * The device's period: what SDL's device thread hands the device at a time (SDL's sample frames at the device's rate:
 * WASAPI's shared engine period, 10 ms on most Windows devices; SDL's dummy driver 1024 frames). On WASAPI the stream
 * asks for the device's shortest shared period (SDL rounds the hint to the engine's fundamental period and clamps it to
 * its minimum and maximum: SDL 3.4 SDL_wasapi.c, IAudioClient3); a device whose engine allows only 10 ms keeps it.
 * Pulls later than two periods (the device's buffer ran dry: a click) are counted; a shortened period that runs late
 * is given up once. */
#define SOUND_SHORT_FRAMES "128"     /* SDL_AUDIO_DEVICE_SAMPLE_FRAMES asked on WASAPI: under any engine's period */
#define SOUND_LATE_GROW 3            /* late pulls within SOUND_LATE_WINDOW lists that give a short period up */
#define SOUND_LATE_WINDOW 2000       /* lists (10 s) */
static double s_period_ms;           /* the device's period, 0 unknown */
static int s_dev_rate = 48000;       /* the stream's rate: the device's own */
static int s_dev_ch = 2;             /* the stream's channels (spatial audio: 6 or 8 on speakers, else 2) */
static int s_short_period;           /* the period is shorter than the device's default (asked on WASAPI): may grow */
static int s_grown;                  /* given up once */
static int s_late;                   /* pulls later than two periods (the device thread adds) */
static double s_last_pull_ms;        /* (the device's thread) */
/* --sound-click-test (a test word, sound-2): each D-pad press on port 1 the game reads (app_pad.c PADRead) puts a 1 ms
 * click into the second list made after that read: the list a sound the game asks for on that step lands in (its
 * driver takes the request at the first AI tick, the voice is mixed at the second; as on the console). The log says
 * each click's list and the time from the read to its push; a microphone hears it at the speaker (handbook/app.md) */
int app_sound_click_test;
int app_sound_crackle_trace;   /* --sound-crackle-trace (crackle-1): each discontinuity at the renderer's output said */
int app_sound_headroom_trace;  /* --sound-headroom-trace (fidelity-1): each moment the mix went over full scale said */
int app_sound_headroom_off;    /* --sound-headroom-off (fidelity-1): the output's levels before its headroom (the test of before) */
/* (fidelity-1) the host's music over the renderer's sound: the largest sum and the samples it clipped (the device's thread) */
static float s_host_peak;
static uint64_t s_host_over, s_host_moments, s_host_frames, s_host_at, s_host_last_over = (uint64_t)1 << 62;
static double s_click_read_ms;
static uint64_t s_click_field;
/* the way to the speakers: the renderer (app_sound_render.c, audio/include/nax/render.h) makes the game's sound at
 * the device's pull from the records of the game's control step. (Until the cut-over, 12-06, the exact mixer's lists
 * went through a queue, nax/queue.h, made at once at each field's end: handbook/app.md "The sound renderer") */
/* the host's music's clock (the host's players below, "The host's players' clock") */
static double s_hm_rate = (double)AI_RATE_DIVIDEND / (double)AI_DIVISOR_32K;   /* (app_sound_rate; NAX_RATE on the device) */
static int s_hm_on_device;                                                     /* mixed at the device's pull */
void *app_sound_pull_thunk(void);   /* app_core.cpp: app_sound_pull with the device thread's convention */
const char *app_sound_library;   /* the library that carries SDL3 (aurora-present), set by the program */
static _Bool (SIM_HOSTCALL *s_gain)(void *, float);   /* SDL_SetAudioStreamGain, once the stream is open */
int app_sound_volume = 100;      /* the launch file's "volume", 0 to 100 (app_core.h) */
int app_sound_muted;             /* --mute: no device opened (agent runs), but for the capture below */
/* APP_SOUND_OPEN_MUTED=1 (a test switch, logged): --mute opens the device all the same, its gain 0 (nothing heard), so a
 * hidden test proves which driver SDL opened and the device's format (a real sound server's open; the frames then keep
 * the clock's pace, as with any open device) */
static int open_muted(void)
{
    static int on = -1;
    if (on < 0) {
        const char *v = getenv("APP_SOUND_OPEN_MUTED");
        on = v && !strcmp(v, "1");
    }
    return on;
}

/* APP_SOUND_DEVICE_WAV=FILE (a test tool): what the device is fed, as its thread pulls it, into FILE (stereo, 16-bit,
 * the stream's rate), and FILE.csv a line a pull ("ms,frames,state": the process's milliseconds, the frames, the
 * device's end state: 0 playing, 1 fading out, 2 silent before its stop). Proves the device's edges without a sound: muted runs (--mute) open the device for it
 * only on SDL's dummy driver (SDL_AUDIODRIVER=dummy, which plays nothing and pulls on the clock as a real one) */
static struct {
    FILE *wav, *csv, *push;   /* push: the main thread's, a line a list ("ms,frames,shown") */
    uint64_t frames;
    int ch;     /* the stream's channels at the capture's start (spatial audio: 6 or 8 on speakers; a later reopen at others is not captured) */
    int lock;   /* the device's thread holds it while it writes; the close takes it for good */
} s_cap;
static double sound_now_ms(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f, t0;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f), QueryPerformanceCounter(&t0);
    QueryPerformanceCounter(&c);
    return (double)(c.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec * 1e-6;
#endif
}
static int capture_wanted(void)
{
    const char *p = getenv("APP_SOUND_DEVICE_WAV"), *drv = getenv("SDL_AUDIODRIVER");
    return p && *p && (!app_sound_muted || (drv && !strcmp(drv, "dummy")));
}
static void capture_header(uint32_t frames)
{
    uint8_t h[44];
    const uint32_t ch = (uint32_t)s_cap.ch, data = frames * 2u * ch;
    memcpy(h, "RIFF", 4);
    LE32(4, 36u + data);
    memcpy(h + 8, "WAVEfmt ", 8);
    LE32(16, 16u);
    LE16(20, 1u);
    LE16(22, ch);
    LE32(24, (uint32_t)s_dev_rate);
    LE32(28, (uint32_t)s_dev_rate * 2u * ch);
    LE16(32, 2u * ch);
    LE16(34, 16u);
    memcpy(h + 36, "data", 4);
    LE32(40, data);
    fseek(s_cap.wav, 0, SEEK_SET);
    fwrite(h, 1, sizeof h, s_cap.wav);
    fseek(s_cap.wav, 0, SEEK_END);
}
static void capture_open(void)
{
    sound_now_ms();   /* (the capture's time 0) */
    const char *p = getenv("APP_SOUND_DEVICE_WAV");
    char csv[1024];
    snprintf(csv, sizeof csv, "%s.csv", p);
    s_cap.wav = fopen(p, "wb");
    s_cap.ch = s_dev_ch;
    s_cap.csv = s_cap.wav ? fopen(csv, "w") : NULL;
    if (!s_cap.wav)
        return;
    capture_header(0);
    if (s_cap.csv)
        fprintf(s_cap.csv, "ms,frames,state\n");
    snprintf(csv, sizeof csv, "%s.push.csv", p);
    if ((s_cap.push = fopen(csv, "w")))
        fprintf(s_cap.push, "ms,frames,shown\n");
    snprintf(csv, sizeof csv, "%s.csv", p);
    app_say("sound: the device's feed captured to %s (and its pulls to %s)", p, csv);
}
static void capture_close(void)
{
    static int closed;
    if (closed++)
        return;
    while (__atomic_exchange_n(&s_cap.lock, 1, __ATOMIC_ACQUIRE))
        ;
    if (!s_cap.wav)
        return;
    capture_header((uint32_t)s_cap.frames);
    fclose(s_cap.wav);
    s_cap.wav = NULL;
    if (s_cap.csv)
        fclose(s_cap.csv), s_cap.csv = NULL;
    if (s_cap.push)
        fclose(s_cap.push), s_cap.push = NULL;
    app_say("sound: the device's feed captured: %llu frames (%.2f s)", (unsigned long long)s_cap.frames,
            (double)s_cap.frames / s_dev_rate);
}
/* (the device's thread) */
static void capture_pull(const int16_t *lr, int frames, int state)
{
    if (!s_cap.wav || s_cap.ch != s_dev_ch || __atomic_exchange_n(&s_cap.lock, 1, __ATOMIC_ACQUIRE))
        return;
    fwrite(lr, 2u * (unsigned)s_dev_ch, (size_t)frames, s_cap.wav);
    s_cap.frames += (uint64_t)frames;
    if (s_cap.csv)
        fprintf(s_cap.csv, "%.2f,%d,%d\n", sound_now_ms(), frames, state);
    __atomic_store_n(&s_cap.lock, 0, __ATOMIC_RELEASE);
}
static void *sdl_sym(void *lib, const char *name)
{
#ifdef _WIN32
    return (void *)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}
/* ---- the device's two edges (the owner, 2026-11-15: "when starting, and ending the program, the audio stutters for a
 * very brief moment") ----
 * The start, before: the device opened at the game's first sound list (its eighth frame) and ran at once on an empty
 * queue, while the program was still in its start (Aurora's, the pipelines' 14 threads, the menu's set-up over the
 * disc: the pushes came with gaps of 350, 590 and 160 ms, APP_SOUND_DEVICE_WAV 2026-11-15); the race's sounds of the
 * grid came, the queue had nothing in reserve, and the pull ran dry within 30 ms of the first sound: four gaps of 7 ms
 * and five granules played again in the first quarter second. And as the queue's length at the device's start stays
 * its length after (the two clocks run alike), it played on a queue of a granule or two. The recomp's emulator has
 * the course's load muted (fzgx_port::LiftLoadPace: "no sound until the course is loaded"); here the same: the game's
 * sound goes to the device only from app_sound_begin (app_main.c: the menu's start, once its set-up over the disc is
 * through, so the title's music from its first list; at once without a menu), and the device, open but paused until
 * then, starts after the start hold (app_main.c: the program's one wait for Aurora's first race pictures, 50-85 ms);
 * the renderer's records are made only while it runs (app_sound_render.c snd_rnd_device).
 * The end, before: the device the device kept pulling while the program tore its drawing down (the pipelines' threads, Aurora's
 * device: 230 ms and more in the owner's log); the queue, still running, found itself empty and filled the gap, and
 * the process's end then cut the device wherever it was. Now the sound stops first, with an edge no buffer can click
 * on: app_sound_end (the frame loop's end, and atexit for every other way out): the device's thread fades what it
 * feeds to zero over SOUND_END_FADE_MS and then feeds silence,
 * and once SOUND_END_SILENCE frames of silence have gone to the device (two of its buffers: SDL's 1024 frames at
 * 32 kHz) the stream is paused (SDL then plays silence itself) and destroyed, the device closed on silence. */
static int s_sound_begun;            /* app_sound_begin: the program's start is over */
/* the game's DSP is the control step (the renderer makes what is heard), but where a mix of the game's own is
 * wanted: a live fade's outgoing race (its lists heard falling through the fade's ring), and the test tools that
 * compare with it (--sound-check records, --sound-fx-check, --ax-record) */
static int lf_outgoing(void);
static int sound_ctl_wanted(void)
{
    if (app_sound_check == 2)
        return 1;
    if (lf_outgoing())
        return 0;
    return !(app_sound_check == 1 || app_sound_fx_check || s_rec_path);
}
/* the game's sound goes to the speakers now (the renderer's records say it: app_sound_render.c) */
int app_sound_heard_now(void)
{
    extern int app_frame_unshown;   /* app_main.c */
    return s_sound_begun && !app_frame_unshown;
}
void app_sound_begin(void)
{
    if (s_sound_begun)
        return;
    s_sound_begun = 1;
    if (app_verbose || s_cap.wav)
        app_say("sound: the program's start is over: the game's sound goes to the device from now");
}
#define SOUND_END_FADE_MS 10
#define SOUND_END_SILENCE 2048
#define SOUND_END_WAIT_MS 300        /* at most (a device that stopped asking) */
static int s_end_state;              /* 0 playing, 1 fading, 2 silent (the main thread asks 1, the device's thread 2) */
static float s_end_gain = 1.0f;      /* (the device's thread) */
static int s_end_silent;             /* frames of silence fed since the fade ended */
static int s_dev_resumed;            /* the device runs (its thread pulls) */
/* (the device's thread) the fade, in place; the state it leaves */
static int end_fade(int16_t *lr, int frames)
{
    const float step = 1.0f / (float)(SOUND_END_FADE_MS * s_dev_rate / 1000);
    int silent = 0;
    for (int i = 0; i < frames; i++) {
        if (s_end_gain > 0.0f) {
            lr[2 * i] = (int16_t)lrintf((float)lr[2 * i] * s_end_gain);
            lr[2 * i + 1] = (int16_t)lrintf((float)lr[2 * i + 1] * s_end_gain);
            s_end_gain -= step;
        } else {
            lr[2 * i] = lr[2 * i + 1] = 0;
            silent++;
        }
    }
    if (s_end_gain <= 0.0f) {
        __atomic_store_n(&s_end_state, 2, __ATOMIC_RELEASE);
        __atomic_add_fetch(&s_end_silent, silent, __ATOMIC_RELEASE);
        return 2;
    }
    return 1;
}
/* (the device's thread) the fade on the channels past the front pair, from the gain `g` it started at */
static void end_fade_more(int16_t *mc, int ch, int frames, float g)
{
    const float step = 1.0f / (float)(SOUND_END_FADE_MS * s_dev_rate / 1000);
    for (int i = 0; i < frames; i++) {
        for (int k = 2; k < ch; k++)
            mc[ch * i + k] = g > 0.0f ? (int16_t)lrintf((float)mc[ch * i + k] * g) : 0;
        if (g > 0.0f)
            g -= step;
    }
}
static void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    const struct timespec t = {0, ms * 1000000L};
    nanosleep(&t, NULL);
#endif
}
void app_sound_end(void)
{
    static int done;
    if (done++)
        return;
    if (s_sdl.stream) {
        const double t0 = sound_now_ms();
        __atomic_store_n(&s_end_state, 1, __ATOMIC_RELEASE);
        while (s_dev_resumed && __atomic_load_n(&s_end_silent, __ATOMIC_ACQUIRE) < SOUND_END_SILENCE &&
               sound_now_ms() - t0 < SOUND_END_WAIT_MS)
            sleep_ms(1);
        const int silent = __atomic_load_n(&s_end_silent, __ATOMIC_ACQUIRE);
        if (s_sdl.pause)
            s_sdl.pause(s_sdl.stream);
        if (s_sdl.destroy)
            s_sdl.destroy(s_sdl.stream);
        s_sdl.stream = NULL;
        app_say("sound: the device stopped on silence: the sound faded out over %d ms, then %.0f ms of silence fed, closed %.0f ms "
                "after the end was asked", SOUND_END_FADE_MS, silent * 1000.0 / s_dev_rate, sound_now_ms() - t0);
        snd_rnd_end_say();
        app_say("sound: the host's music over the game's sound (the decks, Feather, the lobby's tones; fidelity-1): heard %.1f s, "
                "the largest sum %.3f of full scale, samples clipped %llu in %llu moments", (double)s_host_frames / s_dev_rate,
                (double)s_host_peak / 32767.0, (unsigned long long)s_host_over, (unsigned long long)s_host_moments);
        snd_dir_end_say();
        if (app_sound_fx_check)
            snd_fx_check_say();
        app_say("sound: over the run: the device's period %.2f ms, pulls later than two periods %d", s_period_ms,
                __atomic_load_n(&s_late, __ATOMIC_ACQUIRE));
    }
    capture_close();
}

/* the stream on the default device (opened paused) at its own rate, its format said, the renderer started for it:
 * 0, -1 no device (SDL's error stands), -2 the renderer could not start (said; the stream closed). `shortest`: on WASAPI
 * ask for the device's shortest shared period (above) */
/* ---- Spatial audio (surround-1, surround-2; the setting spatial-1): the channels the stream is opened with and the
 * renderer's way, from Options' Spatial audio (app_core.h APP_SPATIAL_*; --sound-spatial-audio over it) and the device's
 * own channels. Stereo: plain stereo as before, nothing placed (SDL hands it to a speaker device as it always did); Headphones: stereo made
 * binaural, whatever the device (render.h); 5.1 and 7.1: the stream opened with 6 or 8 channels and every placed sound
 * panned over those speakers. A speaker choice the device cannot play (it was unplugged, the saved choice kept) plays
 * the nearest it can: 7.1 on a device of 6 or 7 channels as 5.1, either on a device of 4 or 5 channels on its four
 * speakers (quad), on fewer than 4 plain stereo. The menu shows a speaker choice the device cannot play greyed
 * (app_sound_spatial_fits) ---- */
static int s_spatial_setting = APP_SPATIAL_AUDIO_DEFAULT;
int app_sound_spatial_forced = -1;
int app_sound_device_channels;
static int s_dev_hw = 2;   /* the device's own channels at the last opening */
static int s_dev_opened;   /* a device was opened once (s_dev_hw is the device's) */
static const char *layout_name(int ch)
{
    return ch == 1 ? "mono" : ch == 2 ? "stereo" : ch == 3 ? "2.1" : ch == 4 ? "quad" : ch == 5 ? "4.1" : ch == 6 ? "5.1"
         : ch == 7 ? "6.1" : ch == 8 ? "7.1" : "more than 7.1";
}
int app_sound_device_hw(void) { return s_dev_opened ? s_dev_hw : 0; }
int app_sound_spatial_fits(int value, int hw)
{
    return value == APP_SPATIAL_51 ? hw >= 6 : value == APP_SPATIAL_71 ? hw >= 8 : 1;
}
static int spatial_choice(int hw, int *way, const char **why)
{
    const int mode = app_sound_spatial_forced >= 0 ? app_sound_spatial_forced : s_spatial_setting;
    const int forced = app_sound_spatial_forced >= 0;
    s_dev_hw = hw, s_dev_opened = 1;
    if (mode == APP_SPATIAL_HEADPHONES) {
        *way = NAX_SUR_HEADPHONES;
        *why = forced ? "--sound-spatial-audio headphones" : "Spatial audio is Headphones";
        return 2;
    }
    if (mode == APP_SPATIAL_VALUES) {   /* (a test only, for a listening comparison: never the setting's) */
        *way = NAX_SUR_HEADPHONES | NAX_SUR_NO_AIR;
        *why = "--sound-spatial-audio headphones-noair (no air absorption by distance)";
        return 2;
    }
    if (mode == APP_SPATIAL_51 || mode == APP_SPATIAL_71) {
        const int want = mode == APP_SPATIAL_71 ? 8 : 6;
        const int ch = hw >= want ? want : hw >= 6 ? 6 : hw >= 4 ? 4 : 2;
        if (ch == want) {
            *way = NAX_SUR_SPEAKERS;
            *why = mode == APP_SPATIAL_71 ? (forced ? "--sound-spatial-audio 7.1" : "Spatial audio is 7.1")
                                          : (forced ? "--sound-spatial-audio 5.1" : "Spatial audio is 5.1");
            return ch;
        }
        if (ch >= 4) {
            *way = NAX_SUR_SPEAKERS;
            *why = ch == 6 ? "Spatial audio is 7.1 and the device has fewer than 8 channels: 5.1, the nearest it can play"
                           : "Spatial audio is 5.1 or 7.1 and the device has 4 or 5 channels: its four speakers, the nearest it can play";
            return ch;
        }
        *way = NAX_SUR_OFF;
        *why = "Spatial audio is 5.1 or 7.1 and the device has fewer than 4 channels: plain stereo, the nearest it can play";
        return 2;
    }
    *way = NAX_SUR_OFF;
    *why = forced ? "--sound-spatial-audio stereo" : "Spatial audio is Stereo";
    return 2;
}
static void hm_lock(void);
static void hm_unlock(void);
static int device_open(int shortest)
{
    const char *drv = s_sdl.driver_now ? s_sdl.driver_now() : NULL;
    const int asked = shortest && drv && !strcmp(drv, "wasapi") && s_sdl.set_hint;
    if (asked)
        s_sdl.set_hint("SDL_AUDIO_DEVICE_SAMPLE_FRAMES", SOUND_SHORT_FRAMES);
    /* the renderer's stream at the device's own rate (no conversion after it: SDL hands the samples on as made) */
    app_sdl_spec def = {0, 0, 0};
    int def_frames = 0;
    int rate = s_sdl.format_of && s_sdl.format_of(0xFFFFFFFFu, &def, &def_frames) && def.freq >= 22050 && def.freq <= 192000
                   ? def.freq : 48000;
    if (app_sound_device_rate)
        rate = app_sound_device_rate;   /* (--sound-device-rate, a test's) */
    const int hw = app_sound_device_channels ? app_sound_device_channels : def.channels > 0 ? def.channels : 2;
    int way;
    const char *why;
    s_dev_ch = spatial_choice(hw, &way, &why);
    const app_sdl_spec spec = {0x8010, s_dev_ch, rate};
    s_sdl.stream = s_sdl.open(0xFFFFFFFFu, &spec, app_sound_pull_thunk(), NULL);
    if (asked && s_sdl.reset_hint)
        s_sdl.reset_hint("SDL_AUDIO_DEVICE_SAMPLE_FRAMES");   /* (read only at an open: nothing else takes it) */
    if (!s_sdl.stream)
        return -1;
    const uint32_t dev = s_sdl.device_of ? s_sdl.device_of(s_sdl.stream) : 0;
    app_sdl_spec got = {0, 0, 0};
    int frames = 0;
    const int known = dev && s_sdl.format_of && s_sdl.format_of(dev, &got, &frames);
    const char *name = dev && s_sdl.name_of ? s_sdl.name_of(dev) : NULL;
    const int f = got.format;
    const char *fmt = f == 0x8010 ? "S16" : f == 0x8120 ? "F32" : f == 0x8020 ? "S32" : f == 0x0008 ? "U8" : f == 0x8008 ? "S8" : "?";
    app_report("sound", app_sound_muted ? "device, muted" : "device", "SDL's audio driver %s opened \"%s\"%s",
               drv ? drv : "?", name ? name : "the default device",
               app_sound_muted ? " at gain 0 (--mute with APP_SOUND_OPEN_MUTED or a capture)" : "");
    if (known)
        app_say("sound: SDL's audio driver %s opened \"%s\": %s, %d channels, %d Hz, %d-frame buffers (the stream at %d Hz"
                "%s)%s%s; SDL's audio drivers here: %s", drv ? drv : "?", name ? name : "?",
                fmt, got.channels, got.freq, frames, rate, rate == got.freq ? "" : ", converted by SDL", asked ? " (its shortest period asked)" : "",
                app_sound_muted ? " (muted: gain 0, APP_SOUND_OPEN_MUTED)" : "", s_sdl.drivers);
    else
        app_say("sound: SDL's audio driver %s opened the default device (its format not read)%s; SDL's audio drivers here: %s",
                drv ? drv : "?", app_sound_muted ? " (muted: gain 0, APP_SOUND_OPEN_MUTED)" : "", s_sdl.drivers);
    s_period_ms = known && got.freq > 0 && frames > 0 ? frames * 1000.0 / got.freq : 0;
    s_dev_rate = rate;
    s_lf_tab = nax_resample_table_get(app_sound_rate, (double)rate);   /* (a live fade's outgoing race) */
    {   /* the one line: the device's channels, ours, spatial audio on or off and why */
        static const char *const wn[4] = {"stereo, nothing placed", "on the speakers", "made for headphones",
                                          "made for headphones the first build's way"};
        app_say("sound: the device: %d channels (%s%s), the game's stream %d (%s): spatial audio %s: %s%s", hw, layout_name(hw),
                app_sound_device_channels ? ", taken so by --sound-device-channels" : def.channels > 0 ? "" : ", not read: taken as 2",
                s_dev_ch, layout_name(s_dev_ch), wn[(way & NAX_SUR_WAY) <= 3 ? way & NAX_SUR_WAY : 0], why,
                known && got.channels != s_dev_ch ? " (SDL converts to the device's opened channels)" : "");
    }
    if (snd_rnd_open(rate, s_dev_ch, way) != 0) {
        app_say("sound: the renderer could not start (no memory): no sound");
        app_report("sound", "none", "the renderer could not start");
        if (s_sdl.destroy)
            s_sdl.destroy(s_sdl.stream);
        s_sdl.stream = NULL;
        return -2;
    }
    if (s_hm_on_device) {   /* (the host's music at the stream's rate: its players' converters follow, hm_rs_ready) */
        hm_lock();
        s_hm_rate = s_dev_rate;
        hm_unlock();
    }
    app_say("sound: the game's sound is made by the renderer at the device's pull, the stream at the device's own rate");
    /* (a WASAPI engine's default period is 10 ms: a shorter one came from the ask, and may be given up) */
    s_short_period = asked && s_period_ms > 0 && s_period_ms < 9.5;
    /* the launch file's "volume" (the Settings page's Volume): the stream's own gain, linear; the mix, and the WAV,
     * stay the game's own */
    if (app_sound_muted && s_gain)
        s_gain(s_sdl.stream, 0.0f);   /* (opened for the capture or APP_SOUND_OPEN_MUTED: nothing heard) */
    else if (app_sound_volume != 100 && s_gain)
        s_gain(s_sdl.stream, (float)app_sound_volume / 100.0f);
    return 0;
}
/* (the game's thread) a shortened period that ran late SOUND_LATE_GROW times within SOUND_LATE_WINDOW lists is given
 * up, once: the stream reopened at the device's default period (a short silence) */
static void device_late_check(void)
{
    static uint32_t lists;
    static int from;
    if (!s_short_period || s_grown || !s_dev_resumed)
        return;
    const int late = __atomic_load_n(&s_late, __ATOMIC_ACQUIRE);
    if (late - from >= SOUND_LATE_GROW) {
        s_grown = 1;
        const double was = s_period_ms;
        if (s_sdl.pause)
            s_sdl.pause(s_sdl.stream);
        if (s_sdl.destroy)
            s_sdl.destroy(s_sdl.stream);
        s_sdl.stream = NULL;
        s_dev_resumed = 0, snd_rnd_device(0);
        s_last_pull_ms = 0;
        const int r = device_open(0);
        app_say("sound: the device ran late %d times within %d s at its %.2f ms period: reopened at its default period "
                "(%s), once", late - from, SOUND_LATE_WINDOW / 200, was,
                r == 0 ? "open" : "it did not open again: no sound");
        return;
    }
    if (++lists % SOUND_LATE_WINDOW == 0)
        from = late;
}

uint64_t app_frame_number(void);
void app_sound_click_press(void)
{
    snd_rnd_click(nax_rnd_clock_ms());   /* (in the next record, the first list of the field after this read) */
    s_click_read_ms = sound_now_ms();
    s_click_field = app_frame_number();
}

static void sdl_open(void)
{
    s_sdl.tried = 1;
    if ((app_sound_muted && !capture_wanted() && !open_muted()) || !app_sound_library) {
        if (!app_sound_library)
            app_report("sound", "none", "no Aurora library (its SDL3 holds the sound device): a start with no window");
        else
            app_report("sound", "muted", "--mute: no sound device opened");
        return;
    }
#ifdef _WIN32
    /* Windows: aurora-present.dll links SDL3 as its own DLL (SDL3.dll, loaded with it), which exports SDL's names */
    void *lib = (void *)GetModuleHandleA("SDL3.dll");
#else
    void *lib = dlopen(app_sound_library, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
#endif
    if (!lib) {
        app_report("sound", "none", "SDL3 is not loaded (%s)", app_sound_library);
        return;
    }
    _Bool (SIM_HOSTCALL *init)(uint32_t) = (_Bool (SIM_HOSTCALL *)(uint32_t))sdl_sym(lib, "SDL_InitSubSystem");
    void *(SIM_HOSTCALL *open)(uint32_t, const app_sdl_spec *, void *, void *) =
        (void *(SIM_HOSTCALL *)(uint32_t, const app_sdl_spec *, void *, void *))sdl_sym(lib, "SDL_OpenAudioDeviceStream");
    int (SIM_HOSTCALL *resume)(void *) = (int (SIM_HOSTCALL *)(void *))sdl_sym(lib, "SDL_ResumeAudioStreamDevice");
    const char *(SIM_HOSTCALL *err)(void) = (const char *(SIM_HOSTCALL *)(void))sdl_sym(lib, "SDL_GetError");
    s_sdl.put = (int (SIM_HOSTCALL *)(void *, const void *, int))sdl_sym(lib, "SDL_PutAudioStreamData");
    s_sdl.resume = resume;
    s_sdl.pause = (int (SIM_HOSTCALL *)(void *))sdl_sym(lib, "SDL_PauseAudioStreamDevice");
    s_sdl.destroy = (void (SIM_HOSTCALL *)(void *))sdl_sym(lib, "SDL_DestroyAudioStream");
    if (!init || !open || !resume || !s_sdl.put) {
        app_say("sound: %s has no SDL3 audio; no sound", app_sound_library);
        app_report("sound", "none", "the SDL3 loaded has no audio");
        return;
    }
    s_sdl.open = open;
    s_sdl.err = err;
    s_sdl.device_of = (uint32_t (SIM_HOSTCALL *)(void *))sdl_sym(lib, "SDL_GetAudioStreamDevice");
    s_sdl.format_of = (_Bool (SIM_HOSTCALL *)(uint32_t, app_sdl_spec *, int *))sdl_sym(lib, "SDL_GetAudioDeviceFormat");
    s_sdl.name_of = (const char *(SIM_HOSTCALL *)(uint32_t))sdl_sym(lib, "SDL_GetAudioDeviceName");
    s_sdl.set_hint = (_Bool (SIM_HOSTCALL *)(const char *, const char *))sdl_sym(lib, "SDL_SetHint");
    s_sdl.reset_hint = (_Bool (SIM_HOSTCALL *)(const char *))sdl_sym(lib, "SDL_ResetHint");
    /* the drivers this SDL has (Linux: PulseAudio, PipeWire and ALSA when its build found them, each library loaded by
     * name only when tried) and the one it opened: a line each, so a player's log says why there is no sound */
    int (SIM_HOSTCALL *ndrivers)(void) = (int (SIM_HOSTCALL *)(void))sdl_sym(lib, "SDL_GetNumAudioDrivers");
    const char *(SIM_HOSTCALL *driver_at)(int) = (const char *(SIM_HOSTCALL *)(int))sdl_sym(lib, "SDL_GetAudioDriver");
    s_sdl.driver_now = (const char *(SIM_HOSTCALL *)(void))sdl_sym(lib, "SDL_GetCurrentAudioDriver");
    static char drivers[256] = "";
    for (int i = 0, n = ndrivers && driver_at ? ndrivers() : 0; i < n; i++) {
        const char *d = driver_at(i);
        snprintf(drivers + strlen(drivers), sizeof drivers - strlen(drivers), "%s%s", i ? " " : "", d ? d : "?");
    }
    s_sdl.drivers = drivers[0] ? drivers : "(none)";
    s_gain = (_Bool (SIM_HOSTCALL *)(void *, float))sdl_sym(lib, "SDL_SetAudioStreamGain");
    const int opened = init(0x10u) ? device_open(1) : -1;
    if (opened == -2)
        return;   /* (the renderer could not start: said) */
    if (opened != 0) {
        app_say("sound: no audio device (%s); SDL's audio drivers here: %s", err ? err() : "?", s_sdl.drivers);
        app_report("sound", "none", "no audio device: %s; SDL's audio drivers here: %s", err ? err() : "?", s_sdl.drivers);
        s_sdl.stream = NULL;
        return;
    }
    if (capture_wanted())
        capture_open();
    /* the host's music on the device's clock from here (no --wav: a WAV file keeps it in the game's lists) */
    s_hm_on_device = s_wav == NULL;
    if (s_hm_on_device)
        s_hm_rate = s_dev_rate;
    app_say("sound: the host's music (decks, Feather, the lobby's tones) %s", s_hm_on_device
            ? "plays on the device's clock, at its stream's rate: its speed is its own whatever the game's frame rate"
            : "plays in the game's sound lists (a --wav file is written: it takes the mix)");
    app_at_end(app_sound_end);   /* (registered after the drawing's end: runs before it) */
    if (app_verbose)
        app_say("sound: SDL3 audio stream open (%d Hz, %d channels, paused until the start is over), volume %d", s_dev_rate,
                s_dev_ch, app_sound_volume);
}
/* Options' Volume, at once: the stream's gain again (as at its opening) */
void app_sound_set_volume(int volume)
{
    app_sound_volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    if (s_sdl.stream && s_gain && !app_sound_muted)
        s_gain(s_sdl.stream, (float)app_sound_volume / 100.0f);
}
/* Options' Spatial audio (app_sound_render.h): the way at once when the stream's channels stay, else the stream opened
 * again for its channels (a short silence: SOUND's page only) */
void app_sound_set_spatial_audio(int mode)
{
    mode = mode < 0 || mode >= APP_SPATIAL_VALUES ? APP_SPATIAL_AUDIO_DEFAULT : mode;
    if (mode == s_spatial_setting)
        return;
    s_spatial_setting = mode;
    if (!s_sdl.stream || app_sound_spatial_forced >= 0)
        return;
    int way;
    const char *why;
    const int ch = spatial_choice(s_dev_hw, &way, &why);
    if (ch == s_dev_ch) {
        snd_rnd_set_way(way);
        app_say("sound: spatial audio %s on the open stream (%d channels): %s", way == NAX_SUR_HEADPHONES ? "made for headphones"
                : way == NAX_SUR_SPEAKERS ? "on the speakers" : "stereo, nothing placed", s_dev_ch, why);
        return;
    }
    if (s_sdl.pause)
        s_sdl.pause(s_sdl.stream);
    if (s_sdl.destroy)
        s_sdl.destroy(s_sdl.stream);
    s_sdl.stream = NULL;
    s_dev_resumed = 0, snd_rnd_device(0);
    s_last_pull_ms = 0;
    const int r = device_open(0);
    app_say("sound: Spatial audio changed: the device opened again for %d channels (%s)", s_dev_ch,
            r == 0 ? "open" : "it did not open again: no sound");
}
/* 1 when the sound plays (a device open): the frames then keep the clock's pace with or without a window (app_main.c) */
int app_sound_playing(void) { return s_sdl.stream != NULL; }

static void host_mix(int16_t *lr, int frames);
static void said_game(const int16_t *lr, int frames);
static void lf_mix_dev(int16_t *lr, int frames);
/* A game mode's silence (app_step.c: a wreck in the fork's Party mode): every sound of the device cut off and cut in
 * again, abruptly (the owner, 2026-12-13), over 4 ms each way so that no click is heard. On the device's thread, over
 * the last mix. */
static _Atomic int s_mode_muted;
void app_sound_mode_mute(int on) { atomic_store(&s_mode_muted, on ? 1 : 0); }
static void mode_mute(int16_t *b, int ch, int frames)
{
    static float g = 1;
    const float want = atomic_load(&s_mode_muted) ? 0.0f : 1.0f;
    if (g == 1 && want == 1)
        return;
    const float step = 1.0f / 192.0f;   /* (a frame's step at the device's 48 kHz: 4 ms) */
    for (int i = 0; i < frames; i++) {
        g = want < g ? (g - step < want ? want : g - step) : (g + step > want ? want : g + step);
        for (int c = 0; c < ch; c++)
            b[ch * i + c] = (int16_t)((float)b[ch * i + c] * g);
    }
}

/* the device's thread (SDL's stream callback, through app_core.cpp's thunk): `additional` bytes wanted now */
void app_sound_pull(void *stream, int additional, int total)
{
    (void)total;
    /* a pull later than two device periods (+2 ms): the device's buffer ran dry before it (a click), counted */
    const double now = sound_now_ms();
    if (s_period_ms > 0 && s_last_pull_ms > 0 && now - s_last_pull_ms > 2.0 * s_period_ms + 2.0 &&
        !__atomic_load_n(&s_end_state, __ATOMIC_ACQUIRE))
        __atomic_add_fetch(&s_late, 1, __ATOMIC_RELEASE);
    s_last_pull_ms = now;
    int16_t lr[2 * 512], mc[8 * 512];
    const int ch = s_dev_ch;   /* (spatial audio: more than 2 on speakers; the stereo's sounds below on the front pair) */
    for (int left = additional / (2 * ch); left > 0;) {
        const int n = left < 512 ? left : 512;
        snd_rnd_pull(ch == 2 ? lr : mc, n);   /* (the renderer: the game's voices made now, app_sound_render.c) */
        if (ch > 2)
            for (int i = 0; i < n; i++)
                lr[2 * i] = mc[ch * i], lr[2 * i + 1] = mc[ch * i + 1];
        lf_mix_dev(lr, n);     /* (a live fade's outgoing race, falling) */
        said_game(lr, n);
        if (s_hm_on_device)
            host_mix(lr, n);   /* (the host's music on the device's clock) */
        const float g0 = s_end_gain;
        const int end = __atomic_load_n(&s_end_state, __ATOMIC_ACQUIRE) ? end_fade(lr, n) : 0;
        if (ch > 2) {
            for (int i = 0; i < n; i++)
                mc[ch * i] = lr[2 * i], mc[ch * i + 1] = lr[2 * i + 1];
            if (end)   /* (the other channels faded alike) */
                end_fade_more(mc, ch, n, g0);
        }
        mode_mute(ch == 2 ? lr : mc, ch, n);   /* (a game mode's silence over everything: app_sound_mode_mute) */
        capture_pull(ch == 2 ? lr : mc, n, end);
        s_sdl.put(stream, ch == 2 ? lr : mc, n * 2 * ch);
        left -= n;
    }
}

/* APP_SOUND_LOG=1: once a second of sound (200 lists), the device's pulls later than two periods since the last line
 * and the renderer's last field's hand-off (its push to the device's pull that took it, ms) */
static void sound_log(void)
{
    static int on = -1;
    static uint32_t lists;
    static int late_last;
    if (on < 0)
        on = getenv("APP_SOUND_LOG") != NULL;
    if (!on || ++lists % 200)
        return;
    const int late = __atomic_load_n(&s_late, __ATOMIC_ACQUIRE);
    app_say("sound: the device's period %.2f ms, late pulls %d; the renderer's last hand-off %.2f ms", s_period_ms,
            late - late_last, snd_rnd_last_handoff_ms());
    late_last = late;
    snd_dir_say();   /* (the placed voices now: app_sound_dir.c) */
}

/* ---- the host's music players: a track of the disc decoded as the game's CRI library decodes it (audio/src/adx.c),
 * outside every race: the Garage's Feather and the demo's picked track ---- */
#include "app_disc.h"
#include "nax/adx.h"
#include "nax/resample.h"
#define FEATHER_PATH "/snd/adx_bgm/customize.adx"
#define HM_FADE 0.6                    /* seconds from one end to the other */
/* A track's level, the game's own (hm_level): sound.c's BGM start fn_1_A1588 gives a track the output volume of its
 * table (.data 0x2D93C, 0.1 dB; the tracks' paths .data 0x2D7B8), the ADX library hands it to the MIX library
 * (fn_8005A74C), whose volume table (main.dol lbl_80128990, 0.1 dB from -90.4) makes the voices' VE, and the ADX
 * voices' main mix is the table's 0 dB (hard left and right). Traced (SOUND_PB_LOG, 2026-11-14): a course's track at
 * -80 plays as VE 13045, main mix 32767 per side, steady through the race; customize.adx's is -80 too: -8.0 dB, where
 * the measured guess had been -6. */
#define HM_BGM_PATHS 0x2D7B8u          /* main.rel .data: the BGM tracks' paths */
#define HM_BGM_TRACKS 97u
#define HM_BGM_VOLUMES 0x2D93Cu        /* main.rel .data: their output volumes (s16, 0.1 dB) */
#define HM_MIX_TABLE 0x80128990u       /* main.dol: the MIX library's volume table (u16, index 904 + 0.1 dB) */
#define HM_MIX_ZERO 904
/* one track of the disc played by the host: read whole, decoded a block at a time, looped at its loop's blocks (a
 * track without a loop from its start again), converted to the mix's rate by a band-limited converter (nax/resample.h:
 * until decksrc-1 a linear step between two samples, whose aliases came back as loud as -5 dB of an 18 kHz tone at
 * 14 kHz); the converter's history runs on across the loop's jump as the decoder's does */
typedef struct {
    const char *who;                   /* (the log's) */
    char path[64];                     /* the track open, "" none */
    uint8_t *file;
    nax_adx adx;
    nax_adx_channel ch[2];
    uint32_t block, first_loop_block, end_block;
    int16_t pcm[2][32];
    int at;                            /* the next sample of pcm (32: decode the next block) */
    nax_resampler rs;                  /* the track's rate to the mix's (hm_rs_ready: nax/resample.h, band-limited) */
    int lead;                          /* silent frames the converter is given before the track's first (hm_pull) */
    float level, target;               /* its share heard, ramped (HM_FADE, or `ramp` when set) */
    float ramp;                        /* the level's step a sample (0: HM_FADE's) */
    float gain;                        /* the game's level for the track (-6 dB, the old measure, when not found) */
    int tried, ok;
    int loops_left;                    /* the loop's jumps still to make, -1 for ever (a playlist's track: it ends) */
    int jumps;                         /* the loop's jumps made */
    int ended;                         /* played out: silence from here */
    int hold;                          /* kept where it is while silent (a preview over it): not stepped */
    uint64_t blocks_played, blocks_total;   /* (its time left: app_sound_deck_left) */
} hmusic;
static hmusic s_fe = {.who = "Feather", .gain = 0.5f, .loops_left = -1};   /* the Garage's */
/* the music engine's decks (app_music.c): 0 and 1 the source's (a change crossfades from one to the other), 2 a
 * preview's */
#define DECKS 3
static hmusic s_dk[DECKS] = {{.who = "music deck 0", .gain = 0.5f, .loops_left = -1},
                             {.who = "music deck 1", .gain = 0.5f, .loops_left = -1},
                             {.who = "the preview's deck", .gain = 0.5f, .loops_left = -1}};
extern app_disc app_the_disc;
/* The host's players' clock (decksrc-1, the owner 12-03: "The speed itself on the playback is wrong right now. It's
 * slower than normal"): the game makes its sound per game frame (its 5 ms lists on the AI's ticks, app_sound_tick), so
 * a game drawing 50 frames a second makes 50/60 of a second of sound each second, and a track mixed into those lists
 * played 50/60 as fast, its tempo down by that and gaps filled between.
 * With a sound device open (and no --wav file written) the host's music is mixed where the device takes its samples
 * (app_sound_pull, host_mix), on the device's own clock at its rate (NAX_RATE): the music keeps its true speed whatever
 * the game's frame rate, and plays on through the game's loads. Without a device (--mute) or with a --wav file it is
 * mixed into the game's lists as before, on the game's clock (the tests' runs: their WAV and numbers as they were).
 * s_hm_rate is the rate of the samples the host's players make; the lock keeps the device's thread and the game's
 * thread off each other's player state (held for one pull's chunk, at most 512 samples). */
static int s_hm_lock;
static void hm_lock(void)
{
    while (__atomic_exchange_n(&s_hm_lock, 1, __ATOMIC_ACQUIRE))
        ;
}
static void hm_unlock(void) { __atomic_store_n(&s_hm_lock, 0, __ATOMIC_RELEASE); }

static void hm_level(hmusic *m)
{
    char path[64];
    for (uint32_t t = 0; t < HM_BGM_TRACKS; t++) {
        const uint32_t at = app_r32(SIM_DATA(HM_BGM_PATHS) + 4u * t);
        size_t i = 0;
        for (; at && i + 1 < sizeof path; i++)
            if (!(path[i] = (char)*app_g(at + (uint32_t)i)))
                break;
        path[i] = 0;
        if (strcmp(path, m->path) != 0)
            continue;
        int v = (int16_t)app_r16(SIM_DATA(HM_BGM_VOLUMES) + 2u * t);
        v = v < -HM_MIX_ZERO ? -HM_MIX_ZERO : v > 0 ? 0 : v;   /* the table's range (fn_8005A74C: -999 .. 0) */
        const uint32_t ve = app_r16(HM_MIX_TABLE + 2u * (uint32_t)(HM_MIX_ZERO + v)), mix = app_r16(HM_MIX_TABLE + 2u * HM_MIX_ZERO);
        m->gain = (float)((double)ve * (double)mix / 1073741824.0);
        app_say("sound: %s at the game's level for its track %u: %d (0.1 dB), VE %u, main mix %u: gain %.4f (%.1f dB)",
                m->who, t, v, ve, mix, m->gain, 20.0 * log10(m->gain));
        return;
    }
    app_say("sound: %s is not in the game's BGM table: %s at %.2f", m->path, m->who, m->gain);
}

/* a track's file (host memory, malloc'd: the player keeps it) from its start, not heard yet (level 0); loops: 0 for
 * ever (a track without a loop from its start again), N its loop played N times and then it ends (one without, once) */
static void hm_seek(hmusic *m, uint64_t played);
static void hm_seek_primed(hmusic *m, uint64_t played);
static void hm_loops(hmusic *m, int loops);
static int hm_ready(hmusic *m, const char *path, uint32_t len, int loops);
/* made in `n` (not heard by anyone yet), then put in place under the lock, the old file freed after it; with
 * seek_rate, from `played` samples at that rate in (app_sound_deck_load_at) */
static int hm_open_bytes_at(hmusic *m, const char *path, uint8_t *file, uint32_t len, int loops, int seek, uint64_t played,
                            uint32_t seek_rate)
{
    static hmusic n;   /* (the game's thread's: one open at a time) */
    memset(&n, 0, sizeof n);
    n.who = m->who, n.gain = m->gain, n.tried = 1;
    snprintf(n.path, sizeof n.path, "%s", path);
    hm_level(&n);
    n.file = file;
    const int ok = hm_ready(&n, path, len, loops);
    if (ok && seek) {
        const uint64_t at = seek_rate && seek_rate != n.adx.rate ? (uint64_t)((double)played * n.adx.rate / seek_rate) : played;
        hm_seek_primed(&n, at);
        hm_loops(&n, loops);
        app_say("sound: %s from %.3f s in (its loop passed %d times)", n.who, (double)at / n.adx.rate, n.jumps);
    }
    hm_lock();
    uint8_t *old = m->file;
    *m = n;
    hm_unlock();
    free(old);
    return ok;
}
static int hm_open_bytes(hmusic *m, const char *path, uint8_t *file, uint32_t len, int loops)
{
    return hm_open_bytes_at(m, path, file, len, loops, 0, 0, 0);
}
static int hm_ready(hmusic *m, const char *path, uint32_t len, int loops)
{
    const char *who = m->who;
    if (!m->file || !nax_adx_open(&m->adx, m->file, len) || m->adx.channels < 1 || m->adx.channels > 2) {
        app_say("sound: %s is not an ADX the decoder knows (%s)", path, who);
        return 0;
    }
    m->end_block = (m->adx.loop ? m->adx.loop_end : m->adx.samples) / 32u;
    m->first_loop_block = m->adx.loop ? m->adx.loop_start / 32u : 0;
    m->loops_left = loops <= 0 ? -1 : m->adx.loop ? loops - 1 : 0;
    m->blocks_total = m->end_block + (m->loops_left > 0 ? (uint64_t)m->loops_left * (m->end_block - m->first_loop_block) : 0);
    m->at = 32;
    m->ok = 1;
    app_say("sound: %s (%s) ready: %u Hz, %d channels, %.1f s%s%s", who, path, m->adx.rate, m->adx.channels,
            (double)m->adx.samples / m->adx.rate, m->adx.loop ? ", looped" : "",
            loops > 0 ? (m->adx.loop ? ", its loop played twice then the end" : ", once") : "");
    return 1;
}
/* the track read from the disc into host memory (nothing of a race's) on this thread (Feather, read once at the menu's
 * start), played for ever */
static int hm_open(hmusic *m, const char *path)
{
    const int32_t n = app_disc_entry_of(&app_the_disc, path);
    if (n < 0) {
        m->tried = 1;
        app_say("sound: no %s on the disc (%s)", path, m->who);
        return 0;
    }
    const uint32_t len = app_the_disc.e[n].length;
    uint8_t *file = (uint8_t *)malloc(len);
    if (file && app_disc_read(&app_the_disc, (uint32_t)n, 0, file, len) != (int64_t)len)
        free(file), file = NULL;
    return hm_open_bytes(m, path, file, len, 0);
}

static void hm_sample(hmusic *m, int16_t o[2])
{
    if (m->ended) {
        o[0] = o[1] = 0;
        return;
    }
    if (m->at >= 32) {
        if (m->block >= m->end_block) {
            if (m->loops_left == 0) {   /* (a playlist's track played out) */
                m->ended = 1;
                o[0] = o[1] = 0;
                return;
            }
            if (m->loops_left > 0)
                m->loops_left--;
            m->jumps++;
            m->block = m->first_loop_block;   /* the loop: the history goes on, as CRI's stream reads on */
            if (!m->adx.loop)
                memset(m->ch, 0, sizeof m->ch);   /* (a track without one starts again from its start) */
        }
        m->blocks_played++;
        for (int c = 0; c < m->adx.channels; c++)
            if (!nax_adx_decode_block(&m->adx, &m->ch[c], c, m->block, m->pcm[c]))
                memset(m->pcm[c], 0, sizeof m->pcm[c]);
        if (m->adx.channels == 1)
            memcpy(m->pcm[1], m->pcm[0], sizeof m->pcm[0]);
        m->block++, m->at = 0;
    }
    o[0] = m->pcm[0][m->at], o[1] = m->pcm[1][m->at];
    m->at++;
}

static int hm_heard(const hmusic *m) { return m->ok && (m->level > 0 || m->target > 0); }

/* how often its loop plays from here: loops 0 for ever, N its loop N times in all (the jumps made counted; one passed
 * already: it ends at this pass's end), a track without a loop once */
static void hm_loops(hmusic *m, int loops)
{
    const uint64_t len = m->end_block - m->first_loop_block;
    m->loops_left = loops <= 0 ? -1 : m->adx.loop ? (loops - 1 - m->jumps > 0 ? loops - 1 - m->jumps : 0) : 0;
    m->blocks_total = m->blocks_played + (m->block < m->end_block ? m->end_block - m->block : 0) +
                      (m->loops_left > 0 ? (uint64_t)m->loops_left * len : 0);
}
/* The track from `played` samples in (its played stream: the loops counted, as the game's ADXT_GetTime counts them):
 * the blocks before it decoded unheard from HM_SEEK_LEAD blocks back, so the predictor's history is the stream's (an
 * ADX block's samples are made from the two before; a wrong history dies out within a block or two: 64 is far past
 * it), then the samples of its block before it skipped. The same samples as a play from the start. */
#define HM_SEEK_LEAD 64
static void hm_seek(hmusic *m, uint64_t played)
{
    const uint64_t len = m->end_block - m->first_loop_block;
    if (!m->ok || !len)
        return;
    const uint64_t k = played / 32u, from = k > HM_SEEK_LEAD ? k - HM_SEEK_LEAD : 0;
    m->block = (uint32_t)(from < m->end_block ? from : m->first_loop_block + (from - m->end_block) % len);
    m->jumps = from < m->end_block ? 0 : (int)(1 + (from - m->end_block) / len);
    memset(m->ch, 0, sizeof m->ch);
    m->blocks_played = from, m->at = 32, m->loops_left = -1, m->ended = 0;
    int16_t o[2];
    for (uint64_t i = (k - from) * 32u + played % 32u; i > 0; i--)
        hm_sample(m, o);
}
/* the converter's source: `lead` frames of silence, then the track */
static void hm_pull(void *user, int16_t lr[2])
{
    hmusic *m = (hmusic *)user;
    if (m->lead > 0) {
        m->lead--;
        lr[0] = lr[1] = 0;
        return;
    }
    hm_sample(m, lr);
}
/* The track from `played` samples in, its converter's history full: the track's frames before it as a play from the
 * start would have them (half the converter's taps less one), so its first output stands at `played` (silence before
 * the track's start) */
static void hm_seek_primed(hmusic *m, uint64_t played)
{
    const int taps = nax_resample_taps(m->adx.rate, s_hm_rate), lead = taps / 2 - 1;
    const uint64_t from = played >= (uint64_t)lead ? played - (uint64_t)lead : 0;
    hm_seek(m, from);
    memset(&m->rs, 0, sizeof m->rs);
    m->rs.taps = taps;
    m->lead = (int)((uint64_t)lead - (played - from));
    nax_resampler_prime(&m->rs, hm_pull, m);
}
/* (under the lock: a table is built on its first use) the converter for the track's rate to the mix's rate now: kept
 * while they hold; a history primed by hm_seek_primed taken as it is; else from the track's start (or where it is, at
 * the one change of the mix's rate, the device's open) with silence before it */
static void hm_rs_ready(hmusic *m)
{
    const nax_resample_table *t = m->rs.t;
    if (t && t->in_rate == (double)m->adx.rate && t->out_rate == s_hm_rate)
        return;
    t = nax_resample_table_get((double)m->adx.rate, s_hm_rate);
    if (t && !m->rs.t && m->rs.taps == t->taps) {
        m->rs.t = t, m->rs.step = t->in_rate / t->out_rate;
        return;
    }
    nax_resampler_reset(&m->rs, t);
    m->lead = t && m->blocks_played == 0 ? t->taps / 2 - 1 : 0;
    if (t)
        nax_resampler_prime(&m->rs, hm_pull, m);
}

/* Music Volume on the host's players (app_sound_set_mix): ramped over 50 ms as the voices' are, a list (5 ms) at a
 * step; at once while none of them is heard */
static float s_hm_vol = 1.0f;
static void hm_volume_step(int frames, int heard)
{
    const float to = (float)music_mix() / 100.0f, step = (float)(frames / (0.05 * s_hm_rate));
    s_hm_vol = !heard ? to : s_hm_vol < to ? fminf(s_hm_vol + step, to) : fmaxf(s_hm_vol - step, to);
}

/* one output sample: the level ramped a step, the track there through the converter (at its level and gain) */
static void hm_step(hmusic *m, float ramp, float out[2])
{
    if (m->ramp > 0)
        ramp = m->ramp;
    m->level += m->target > m->level ? fminf(ramp, m->target - m->level) : -fminf(ramp, m->level - m->target);
    hm_rs_ready(m);   /* (the rate of the clock that plays it: s_hm_rate) */
    float y[2];
    nax_resampler_step(&m->rs, hm_pull, m, y);
    const float f = m->level * m->gain * s_hm_vol;
    out[0] = y[0] * f, out[1] = y[1] * f;
}
static int16_t clip16(float v)
{
    const float a = fabsf(v);
    if (a > s_host_peak)
        s_host_peak = a;
    if (a > 32767.0f)
        s_host_over++;
    return (int16_t)(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
}

/* ---- the Garage's music (menu_garage.c, garage_music): "Feather", the game's own garage track (customize.adx, the
 * customize mode's), over the game's sound while the menu shows the Garage. The game is not touched: its sound, the
 * course's music included, goes on as ever and is only turned down here, the way the replay's sound gate does
 * (fzgx/sound_gate.h), so the course's music is where it would be when it comes back. Both levels ramp (HM_FADE) so
 * no edge clicks; the WAV (tests) gets the mix. */
/* the file read once, at the menu's start (no read while the sweep plays) */
void app_sound_garage_open(void)
{
    if (!s_fe.tried)
        hm_open(&s_fe, FEATHER_PATH);
}

/* 0 the game's sound .. 1 Feather's, from the menu each frame (its own fade again after a race's end of it) */
void app_sound_garage(float to_garage)
{
    hm_lock();
    s_fe.target = to_garage < 0 ? 0 : to_garage > 1 ? 1 : to_garage, s_fe.ramp = 0;
    hm_unlock();
}
float app_sound_garage_level(void) { return s_fe.ok ? s_fe.level : 0; }   /* (app_music.c's APP_MUSIC_LOG) */

/* the mix, in place: the game's samples (the demo's picked track with them) down by the level, Feather's up */
static void feather_mix(int16_t *lr, int frames)
{
    const float ramp = 1.0f / (float)(HM_FADE * s_hm_rate);
    for (int i = 0; i < frames; i++) {
        float fe[2];
        hm_step(&s_fe, ramp, fe);
        const float g = 1.0f - s_fe.level;
        lr[2 * i] = clip16((float)lr[2 * i] * g + fe[0]);
        lr[2 * i + 1] = clip16((float)lr[2 * i + 1] * g + fe[1]);
    }
}

/* ---- the lobby's tones (the launcher's LobbyTones.cs, its moments' fallback and the urgent notice's own; app_attention
 * below): four short quiet tones made here from a few notes each, worked out when asked (no sound file), mixed over
 * everything else (after Feather) until they end. The player's Master Volume is the stream's gain over all of it; a
 * muted run (--mute) opens no device and hears nothing. Asked on the game's thread; the mix may run on a rollback
 * worker's, so a tone is written into the buffer the mix is not reading (two, by the serial) and then published. */
#define TONE_PI 3.14159265358979323846
#define TONE_MOST 140000                 /* samples: the longest tone (0.70 s) at 192 kHz (the device's rate), with room */
static int16_t s_tone_buf[2][TONE_MOST];
static int s_tone_len[2];
static _Atomic unsigned s_tone_serial;   /* bumped by each tone asked: the mix starts it from its first sample */
static unsigned s_tone_seen;             /* (the mix's) */
static int s_tone_at = TONE_MOST;        /* (the mix's) the next sample; past the end: none sounds */
/* LobbyTones.Notes: a question for the vote (E5, A5), a double tap and a step up for the machines (G5, G5, C6), a
 * rising chord for the start (C5, E5, G5, C6); an urgent notice two quick high taps (B5, B5). {Hz, start, length}
 * Then a game mode's cues (app_sound_cue below, menu.h menu_mode_cue), by what its `say` line tells: a heads-up for
 * what comes next, two quick notes up (A5, D6); a line with no mark, a bell's fifth (C6 with G6); a good one, a quick
 * major run up (E5, G#5, B5, E6); a bad one, three notes down (Eb5, Bb4, Eb4); the round's last seconds, an alarm
 * of four quick high notes (A5, E6, A5, E6); a second's tick (A5), a late second's (E6 with its octave); the wait's
 * end, a bright chord (C6, G6, C7); a blast, three low notes together (E2, A1, A2); an energy drain's beam taking hold,
 * the racer's own a quick run up (A4, D5, G5, D6) and another's on it the same run down (D6, G5, D5, G4), and the beat
 * while it holds, one soft low note (E4). */
#define TONES 16
#define TONE_CUES 4   /* the first of a mode's cues */
static const double s_tone_notes[TONES][4][3] = {
    {{659.26, 0.00, 0.16}, {880.00, 0.11, 0.24}},
    {{783.99, 0.00, 0.12}, {783.99, 0.14, 0.12}, {1046.50, 0.28, 0.26}},
    {{523.25, 0.00, 0.14}, {659.26, 0.12, 0.14}, {783.99, 0.24, 0.14}, {1046.50, 0.36, 0.34}},
    {{987.77, 0.00, 0.07}, {987.77, 0.10, 0.09}},
    {{880.00, 0.00, 0.09}, {1174.66, 0.10, 0.16}},
    {{1046.50, 0.00, 0.34}, {1567.98, 0.00, 0.34}},
    {{659.26, 0.00, 0.08}, {830.61, 0.07, 0.08}, {987.77, 0.14, 0.08}, {1318.51, 0.21, 0.30}},
    {{622.25, 0.00, 0.13}, {466.16, 0.12, 0.13}, {311.13, 0.24, 0.36}},
    {{880.00, 0.00, 0.10}, {1318.51, 0.11, 0.10}, {880.00, 0.22, 0.10}, {1318.51, 0.33, 0.28}},
    {{880.00, 0.00, 0.07}},
    {{1318.51, 0.00, 0.11}, {2637.02, 0.00, 0.11}},
    {{1046.50, 0.00, 0.55}, {1567.98, 0.00, 0.55}, {2093.00, 0.00, 0.55}},
    {{82.41, 0.00, 0.60}, {55.00, 0.00, 0.65}, {110.00, 0.00, 0.30}},
    {{440.00, 0.00, 0.07}, {587.33, 0.05, 0.07}, {783.99, 0.10, 0.07}, {1174.66, 0.15, 0.28}},
    {{1174.66, 0.00, 0.07}, {783.99, 0.05, 0.07}, {587.33, 0.10, 0.07}, {392.00, 0.15, 0.32}},
    {{329.63, 0.00, 0.16}},
};
static const int s_tone_count[TONES] = {2, 3, 4, 2, 2, 2, 4, 3, 4, 1, 2, 3, 3, 4, 4, 1};
#define CUE_BEAT 11                      /* a mode's cue: an energy drain's beat (below) */
static _Atomic long long s_tone_until;   /* sound_now_ms when the last tone made ends */
/* LobbyTones.Samples: each note a sine with a soft second partial, a 6 ms rise and a fall to nothing, the whole at
 * Peak (0.32) of full scale times volume / 100 */
static void tone_make(int tone, int volume, double peak)
{
    if (tone < 0 || tone >= TONES)
        return;
    static float mix[TONE_MOST];
    const double rate = s_hm_on_device ? s_hm_rate : app_sound_rate;   /* (the rate it is mixed at) */
    double end = 0;
    for (int k = 0; k < s_tone_count[tone]; k++)
        end = fmax(end, s_tone_notes[tone][k][1] + s_tone_notes[tone][k][2]);
    int n = (int)(rate * (end + 0.02));
    n = n > TONE_MOST ? TONE_MOST : n;
    memset(mix, 0, sizeof mix);
    for (int k = 0; k < s_tone_count[tone]; k++) {
        const double hz = s_tone_notes[tone][k][0], len = s_tone_notes[tone][k][2];
        const int first = (int)(rate * s_tone_notes[tone][k][1]), count = (int)(rate * len);
        for (int i = 0; i < count && first + i < n; i++) {
            const double t = i / rate, rise = fmin(1, t / 0.006), fall = exp(-5 * t / len), last = fmin(1, (len - t) / 0.01);
            mix[first + i] += (float)((sin(2 * TONE_PI * hz * t) + 0.18 * sin(4 * TONE_PI * hz * t)) * rise * fall * last);
        }
    }
    float top = 0;
    for (int i = 0; i < n; i++)
        top = fmaxf(top, fabsf(mix[i]));
    const double v = volume < 0 ? 0 : volume > 100 ? 100 : volume;
    const double scale = top > 0 ? 32767.0 * peak * (v / 100.0) / top : 0;
    const unsigned next = atomic_load(&s_tone_serial) + 1;
    int16_t *out = s_tone_buf[next & 1];
    for (int i = 0; i < n; i++)
        out[i] = (int16_t)lrint(mix[i] * scale);
    s_tone_len[next & 1] = n;
    atomic_store(&s_tone_serial, next);
    atomic_store(&s_tone_until, (long long)(sound_now_ms() + 1000.0 * n / rate));
}
void app_sound_tone(int tone, int volume)
{
    if (tone >= 0 && tone < TONE_CUES)
        tone_make(tone, volume, 0.32);
}
/* A game mode's cue (menu.h menu_mode_cue: 0 a heads-up, 1 a line, 2 a good one, 3 a bad one, 4 the alarm, 5 a
 * second's tick, 6 a late second's, 7 the wait's end, 8 a blast; 9 and 10 an energy drain's beam taking hold, the
 * racer's own and another's on it, 11 its beat, menu.h menu_mode_drain), from the menu's race
 * overlay when the mode's `say` line changes: a tone over the race's sound, louder than the lobby's (0.55 of full
 * scale: an engine runs under it), at Options' "Lobby sounds volume" and silent with those sounds muted. One tone sounds
 * at a time and a new one takes the last one's place: the drain's beat, which comes every second, is half as loud and is
 * left out while another tone still sounds, so it never cuts a line's cue short. */
void app_sound_cue(int cue)
{
    if (cue < 0 || cue >= TONES - TONE_CUES)
        return;
    app_settings st;
    app_settings_get(&st);
    if (st.sound_muted || st.sound_volume <= 0)
        return;
    if (cue == CUE_BEAT && (double)atomic_load(&s_tone_until) > sound_now_ms())
        return;
    tone_make(TONE_CUES + cue, st.sound_volume, cue == CUE_BEAT ? 0.28 : 0.55);
}
static int tone_heard(void) { return atomic_load(&s_tone_serial) != s_tone_seen || s_tone_at < s_tone_len[s_tone_seen & 1]; }
static void tone_mix(int16_t *lr, int frames)
{
    const unsigned serial = atomic_load(&s_tone_serial);
    if (serial != s_tone_seen)
        s_tone_seen = serial, s_tone_at = 0;
    const int16_t *t = s_tone_buf[s_tone_seen & 1];
    const int len = s_tone_len[s_tone_seen & 1];
    for (int i = 0; i < frames && s_tone_at < len; i++, s_tone_at++) {
        lr[2 * i] = clip16((float)lr[2 * i] + t[s_tone_at]);
        lr[2 * i + 1] = clip16((float)lr[2 * i + 1] + t[s_tone_at]);
    }
}

/* ---- the laugh (app_sound.h app_sound_laugh): Blood Falcon's, from the film before story chapter 6, where Black
 * Shadow has the bomb put on the Blue Falcon (the owner, 2026-12-13: "his laugh from the cutscene of the mission
 * with the speed bomb"; the start of his interview answer blood_16.ahx, tried first, was "the wrong laugh"). The film
 * is movie/story06A.sfd, a Sofdec stream: an MPEG program stream whose audio packets (stream 0xC0) carry one ADX
 * (24 kHz, two channels, 66.5 s). Its subtitles (movie/story06Ae.txt, in frames of a 30th) end with "You and Blue
 * Falcon can die together." at 53.3 s; from 55.55 to 58.95 s a voice at the picture's middle (the two channels alike,
 * as every spoken line of the film is) comes in five bursts half a second apart with no subtitle: the laugh. The
 * place is measured from the sound's level, not heard: LAUGH_FROM and LAUGH_TO are the two numbers to move if it is
 * off. Read from the player's own disc once, on a thread of its own (38 MB), the two channels' sum decoded and
 * brought to the mix's rate, and played by the host's mix at Options' Sound Effects Volume; nothing of a race reads
 * it. */
#ifndef _WIN32
#include <pthread.h>
#endif
#define LAUGH_PATH "/movie/story06A.sfd"
/* (2026-12-13: the owner picked this place by ear from six cut out as WAV files, "53.2 to 55.6 fits, a second
 * shorter": the second is taken from its end) */
#define LAUGH_FROM 53.20
#define LAUGH_TO 54.60
static int16_t *s_laugh;                 /* the samples, at the mix's rate, once ready */
static int s_laugh_len;
static _Atomic int s_laugh_state;        /* 0 not asked, 1 being read, 2 ready, -1 none (no file, not the stream expected) */
static _Atomic int s_laugh_wanted;       /* asked for while it was being read: played when ready */
static _Atomic unsigned s_laugh_serial;  /* bumped by each laugh asked: the mix starts it from its first sample */
static unsigned s_laugh_seen;            /* (the mix's) */
static int s_laugh_at = 1 << 30;         /* (the mix's) the next sample; past the end: none sounds */
/* the audio stream of an MPEG program stream: every packet 0xC0's payload, in order (MPEG-1 packet headers: stuffing,
 * the buffer's two bytes, the time stamps) */
static uint8_t *sfd_audio(const uint8_t *d, size_t n, size_t *len)
{
    uint8_t *out = (uint8_t *)malloc(n / 8 + 4096);
    size_t cap = n / 8 + 4096, at = 0, i = 0;
    while (out && i + 6 <= n) {
        if (d[i] != 0 || d[i + 1] != 0 || d[i + 2] != 1) {
            i++;
            continue;
        }
        const uint8_t id = d[i + 3];
        if (id == 0xB9)
            break;
        if (id == 0xBA) {
            i += 12;
            continue;
        }
        if (id < 0xBB) {
            i += 4;
            continue;
        }
        const size_t ln = (size_t)d[i + 4] << 8 | d[i + 5], body = i + 6, end = body + ln;
        if (end > n)
            break;
        if (id == 0xC0) {
            size_t k = body;
            while (k < end && d[k] == 0xFF)
                k++;
            if (k + 1 < end && (d[k] & 0xC0) == 0x40)
                k += 2;
            if (k < end)
                k += (d[k] & 0xF0) == 0x20 ? 5 : (d[k] & 0xF0) == 0x30 ? 10 : 1;
            if (k < end) {
                if (at + (end - k) > cap) {
                    cap = (at + (end - k)) * 2;
                    uint8_t *more = (uint8_t *)realloc(out, cap);
                    if (!more) {
                        free(out);
                        return NULL;
                    }
                    out = more;
                }
                memcpy(out + at, d + k, end - k);
                at += end - k;
            }
        }
        i = end;
    }
    *len = at;
    return out;
}
static void laugh_read(void)
{
    int ok = 0;
    const int32_t n = app_disc_entry_of(&app_the_disc, LAUGH_PATH);
    uint8_t *file = NULL, *adx = NULL;
    size_t adx_len = 0;
    if (n >= 0) {
        const uint32_t len = app_the_disc.e[n].length;
        file = (uint8_t *)malloc(len);
        if (file && app_disc_read(&app_the_disc, (uint32_t)n, 0, file, len) == (int64_t)len)
            adx = sfd_audio(file, len, &adx_len);
        free(file);
    }
    nax_adx a;
    if (adx && nax_adx_open(&a, adx, adx_len) && a.channels >= 1 && a.channels <= 2 && a.rate >= 8000) {
        const double rate = s_hm_on_device ? s_hm_rate : app_sound_rate;
        const uint32_t b0 = (uint32_t)(LAUGH_FROM * a.rate) / 32u, b1 = (uint32_t)(LAUGH_TO * a.rate) / 32u + 1u;
        const uint32_t lead = b0 > 8u ? 8u : b0;   /* (blocks decoded before it for the decoder's history) */
        const uint32_t blocks = b1 - b0;
        float *mono = (float *)calloc((size_t)blocks * 32u + 32u, sizeof(float));
        nax_adx_channel ch[2];
        memset(ch, 0, sizeof ch);
        uint32_t got = 0;
        for (uint32_t b = b0 - lead; mono && b < b1; b++) {
            int16_t pcm[2][32];
            int full = 1;
            for (int c = 0; c < a.channels; c++)
                if (!nax_adx_decode_block(&a, &ch[c], c, b, pcm[c]))
                    full = 0;
            if (!full)
                break;
            if (b >= b0) {
                for (int i = 0; i < 32; i++)
                    mono[got + (uint32_t)i] = a.channels == 2 ? ((float)pcm[0][i] + (float)pcm[1][i]) * 0.5f : (float)pcm[0][i];
                got += 32u;
            }
        }
        if (mono && got > a.rate / 2u && rate > 8000) {
            float top = 1;
            for (uint32_t i = 0; i < got; i++)
                top = fmaxf(top, fabsf(mono[i]));
            const int len = (int)((double)got * rate / a.rate);
            int16_t *out = (int16_t *)malloc((size_t)len * sizeof(int16_t));
            const int edge = (int)(rate * 0.03);   /* (30 ms in and out: the cut is inside the film's sound) */
            for (int i = 0; out && i < len; i++) {
                const double at = (double)i * a.rate / rate;
                const uint32_t k = (uint32_t)at;
                const float f = (float)(at - k), v = mono[k] + (mono[k + 1 < got ? k + 1 : k] - mono[k]) * f;
                const float env = i < edge ? (float)i / (float)edge : i > len - edge ? (float)(len - i) / (float)edge : 1.0f;
                out[i] = (int16_t)lrintf(v / top * 29000.0f * env);
            }
            if (out) {
                s_laugh = out, s_laugh_len = len;
                ok = 1;
                app_say("sound: the laugh is ready: %s, %.2f to %.2f s, %u Hz, %d samples at %.0f Hz", LAUGH_PATH, LAUGH_FROM,
                        LAUGH_TO, a.rate, len, rate);
            }
        }
        free(mono);
    }
    free(adx);
    if (!ok)
        app_say("sound: no laugh: %s is not on the disc or not the stream expected", LAUGH_PATH);
    atomic_store(&s_laugh_state, ok ? 2 : -1);
    if (ok && atomic_exchange(&s_laugh_wanted, 0))
        atomic_fetch_add(&s_laugh_serial, 1);
}
#ifdef _WIN32
static DWORD WINAPI laugh_thread(LPVOID arg)
{
    (void)arg;
    laugh_read();
    return 0;
}
#else
static void *laugh_thread(void *arg)
{
    (void)arg;
    laugh_read();
    return NULL;
}
#endif
/* play 0: have it read (once; nothing more while it is being read or there is none); 1: the laugh, from its start */
void app_sound_laugh(int play)
{
    int none = 0;
    if (atomic_compare_exchange_strong(&s_laugh_state, &none, 1)) {
#ifdef _WIN32
        HANDLE h = CreateThread(NULL, 256 * 1024, laugh_thread, NULL, 0, NULL);
        if (!h)
            atomic_store(&s_laugh_state, -1);
        else
            CloseHandle(h);
#else
        pthread_t th;
        if (pthread_create(&th, NULL, laugh_thread, NULL) != 0)
            atomic_store(&s_laugh_state, -1);
        else
            pthread_detach(th);
#endif
    }
    if (!play)
        return;
    const int st = atomic_load(&s_laugh_state);
    if (st == 2)
        atomic_fetch_add(&s_laugh_serial, 1);
    else if (st == 1)
        atomic_store(&s_laugh_wanted, 1);
}
static int laugh_heard(void)
{
    return atomic_load(&s_laugh_state) == 2 && (atomic_load(&s_laugh_serial) != s_laugh_seen || s_laugh_at < s_laugh_len);
}
static void laugh_mix(int16_t *lr, int frames)
{
    const unsigned serial = atomic_load(&s_laugh_serial);
    if (serial != s_laugh_seen)
        s_laugh_seen = serial, s_laugh_at = 0;
    const float gain = (float)s_mix_effects / 100.0f;
    for (int i = 0; i < frames && s_laugh_at < s_laugh_len; i++, s_laugh_at++) {
        const float v = (float)s_laugh[s_laugh_at] * gain;
        lr[2 * i] = clip16((float)lr[2 * i] + v);
        lr[2 * i + 1] = clip16((float)lr[2 * i + 1] + v);
    }
}

/* The launcher's Attention (Launcher.App Attention.cs, MainWindow OnMoment and OnNotice), for the lobby's moments
 * (net_lobby.h APP_LOBBY_*, through app_lobby_attention): the course vote and the machine stage, their tone and the
 * window's flash; a warning notice the flash; an urgent notice the flash and its own tone. The settings are the
 * launcher's: soundVolume (the tones' loudness), soundMuted (no tones), noticesSilent (the notices neither flash nor
 * sound). The flash never takes the focus or raises the window, and does nothing while the window is in front or not
 * shown (app_window_flash). The game's own menu sounds, the launcher's first choice for the two moments, are not
 * played: native's menu has no interface sounds yet, so the launcher's own tones (its fallback) are what sounds. */
int app_window_flash(void);   /* app_window.c (Windows), app_window_sdl.c (Linux) */
void app_sound_attention(int moment)
{
    static const char *const words[] = {"the course vote", "the machine stage", "a warning notice", "an urgent notice"};
    static const int tones[] = {0, 1, -1, 3};
    if (moment < 0 || moment > 3)
        return;
    app_settings st;
    app_settings_get(&st);
    if (moment >= 2 && st.notices_silent) {
        app_say("attention: %s: none (notices silent)", words[moment]);
        return;
    }
    const int tone = tones[moment] >= 0 && !st.sound_muted && st.sound_volume > 0 ? tones[moment] : -1;
    if (tone >= 0)
        app_sound_tone(tone, st.sound_volume);
    const int flashed = app_window_flash();
    char tw[40];
    if (tone >= 0)
        snprintf(tw, sizeof tw, "a tone at volume %d", st.sound_volume);
    else
        snprintf(tw, sizeof tw, "no tone");
    app_say("attention: %s: %s%s%s", words[moment], tw,
            tone >= 0 ? (app_sound_playing() ? "" : " (no sound device)") : st.sound_muted ? " (muted)" : "",
            flashed ? ", the window flashes" : ", no flash (the window is in front or not shown)");
}

/* ---- the music engine's decks (app_music.c: the playlists, the courses' music, the demo's; app_music.h) ----
 * Played by the host, not by a race: in the menu's demo the races play no music of their own while a deck plays
 * (sim_demo.c), so a course switch (the next race in its own memory, app_races.h) goes on under it, the track neither
 * restarted nor faded: the decks are mixed after the switch's fade (app_sound_fade). In a race the game's music runs
 * as ever and the mixer leaves its voices out (app_sound_game_music). Each deck has its own fade; the engine reads the
 * files on a thread of its own and hands them here (the frame never reads the disc for a track). */
int app_sound_deck_load(int d, uint8_t *file, uint32_t len, const char *path, int loops)
{
    if (d < 0 || d >= DECKS)
        return free(file), 0;
    return hm_open_bytes(&s_dk[d], path, file, len, loops);
}
/* the same from `played` samples in at `rate` (another player's place: the game's, its loops counted) */
int app_sound_deck_load_at(int d, uint8_t *file, uint32_t len, const char *path, int loops, uint64_t played, uint32_t rate)
{
    if (d < 0 || d >= DECKS)
        return free(file), 0;
    return hm_open_bytes_at(&s_dk[d], path, file, len, loops, 1, played, rate);
}
/* how often deck d's track loops from here on (hm_loops: 0 for ever, N in all) */
void app_sound_deck_loops(int d, int loops)
{
    hm_lock();
    if (d >= 0 && d < DECKS && s_dk[d].ok && !s_dk[d].ended)
        hm_loops(&s_dk[d], loops);
    hm_unlock();
}
/* deck d's level to `to` over `seconds` (0: at once) */
void app_sound_deck_fade(int d, float to, double seconds)
{
    if (d < 0 || d >= DECKS)
        return;
    hmusic *m = &s_dk[d];
    hm_lock();
    m->target = to < 0 ? 0 : to > 1 ? 1 : to;
    if (seconds <= 0)
        m->level = m->target, m->ramp = 0;
    else
        m->ramp = (float)(1.0 / (seconds * s_hm_rate));
    hm_unlock();
}
void app_sound_deck_hold(int d, int hold)
{
    if (d >= 0 && d < DECKS) {
        hm_lock();
        s_dk[d].hold = hold != 0;
        hm_unlock();
    }
}
/* seconds until deck d's track ends: -1 for ever, -2 nothing on it */
double app_sound_deck_left(int d)
{
    if (d < 0 || d >= DECKS || !s_dk[d].ok)
        return -2;
    const hmusic *m = &s_dk[d];
    hm_lock();
    const double s = m->ended ? 0 : m->loops_left < 0 ? -1
                   : (double)(m->blocks_total > m->blocks_played ? m->blocks_total - m->blocks_played : 0) * 32.0 / (double)m->adx.rate;
    hm_unlock();
    return s;
}
float app_sound_deck_level(int d) { return d >= 0 && d < DECKS ? s_dk[d].level : 0; }
/* deck d's place: the seconds of its track played (its loops counted), -1 nothing on it */
double app_sound_deck_played(int d)
{
    if (d < 0 || d >= DECKS || !s_dk[d].ok || !s_dk[d].adx.rate)
        return -1;
    const hmusic *m = &s_dk[d];
    hm_lock();
    const uint64_t n = m->blocks_played * 32u - (uint64_t)(m->blocks_played ? 32 - m->at : 0);
    const double s = (double)n / (double)m->adx.rate;
    hm_unlock();
    return s;
}
/* the game's music voices' level in the mix (app_sound_game_music's, the shown race's) */
float app_sound_game_music_level(void) { return (float)s_gm / 32768.0f; }
static int deck_heard(const hmusic *m) { return hm_heard(m) && !(m->hold && m->level <= 0 && m->target <= 0); }
static int decks_heard(void)
{
    for (int d = 0; d < DECKS; d++)
        if (deck_heard(&s_dk[d]))
            return 1;
    return 0;
}
static void decks_mix(int16_t *lr, int frames)
{
    const float ramp = 1.0f / (float)(HM_FADE * s_hm_rate);
    for (int d = 0; d < DECKS; d++) {
        hmusic *m = &s_dk[d];
        if (!deck_heard(m))
            continue;
        for (int i = 0; i < frames; i++) {
            float pk[2];
            hm_step(m, ramp, pk);
            lr[2 * i] = clip16((float)lr[2 * i] + pk[0]);
            lr[2 * i + 1] = clip16((float)lr[2 * i + 1] + pk[1]);
        }
    }
}

/* ---- A real race runs alone (app_alone.h): the host's music ends ----
 * Feather and the decks are the menu's music; a race has the game's own. At a race's first frame as the shown one each
 * falls silent over ALONE_FADE (no edge) and nothing raises it again until the menu is back: the menu set Feather's
 * level each frame it drew the Garage, and a race that took the program with the Garage open (the lobby's race while
 * its sweep out was still on the way) left it standing at that level for the whole race (the owner, 2026-11-17: "I
 * hear the garage music always in the background"). Once silent the decks' tracks are given back
 * (app_sound_host_music_close); Feather's file, read once at the menu's start, stays as bytes, not stepped. */
#define ALONE_FADE 0.25
void app_sound_host_music_end(void)
{
    const float ramp = (float)(1.0 / (ALONE_FADE * s_hm_rate));
    if (s_fe.ok && (s_fe.level > 0 || s_fe.target > 0))
        app_say("sound: a race starts: Feather ends (it stood at %.2f, wanted at %.2f)", s_fe.level, s_fe.target);
    hm_lock();
    s_fe.target = 0, s_fe.ramp = ramp;
    for (int d = 0; d < DECKS; d++)
        s_dk[d].target = 0, s_dk[d].ramp = ramp, s_dk[d].hold = 0;
    hm_unlock();
}
/* the host's players still heard, in words; the count */
int app_sound_host_music_heard(char *out, unsigned n)
{
    int heard = 0;
    unsigned k = 0;
    out[0] = 0;
    for (int d = -1; d < DECKS; d++) {
        const hmusic *m = d < 0 ? &s_fe : &s_dk[d];
        if (!hm_heard(m))
            continue;
        heard++;
        if (k + 1 < n) {
            const int w = snprintf(out + k, n - k, "%s%s heard at %.2f (wanted at %.2f)", k ? ", " : "", m->who, m->level, m->target);
            k = w < 0 ? k : k + (unsigned)w >= n ? n - 1 : k + (unsigned)w;
        }
    }
    return heard;
}
/* the silent decks' tracks given back (the engine reads a track again when the menu's source plays again) */
void app_sound_host_music_close(void)
{
    for (int d = 0; d < DECKS; d++) {
        hmusic *m = &s_dk[d];
        hm_lock();
        if (hm_heard(m) || !m->file) {
            hm_unlock();
            continue;
        }
        const char *who = m->who;
        const float gain = m->gain;
        uint8_t *file = m->file;
        memset(m, 0, sizeof *m);
        m->who = who, m->gain = gain, m->loops_left = -1;
        hm_unlock();
        free(file);
    }
}

/* ---- the music's band levels (the demo picker's level bars, menu_picker.c) ----
 * Read from the samples the program hands on (sound_out): the game's sound after the course switch's fade, with the
 * demo's picked track in it, before Feather and before the player's volume (the device's gain, or no device at all
 * under --mute), so the bars move in a muted test as when heard. Under the menus that is the music alone: the race's
 * sounds are off there (app_sound_race_sounds), so the mix is its music voices'. Four band-pass filters (the RBJ
 * cookbook's, Q 1) on the mono sum, their energy summed until the menu reads it (once a frame): host memory only. */
enum { MB_BANDS = 4 };
static const float MB_HZ[MB_BANDS] = {90.0f, 350.0f, 1400.0f, 5600.0f};
static struct {
    int ready;
    float b0[MB_BANDS], b2[MB_BANDS], a1[MB_BANDS], a2[MB_BANDS], z1[MB_BANDS], z2[MB_BANDS];
    double e[MB_BANDS];
    uint32_t n, reads;
    double ns;                        /* (the filters' time since the last line of it) */
} s_mb;
static double mb_now_ns(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static void mb_feed(const int16_t *lr, int frames)
{
    const double t0 = mb_now_ns();
    if (!s_mb.ready) {
        for (int b = 0; b < MB_BANDS; b++) {
            const double w = 2.0 * 3.14159265358979 * MB_HZ[b] / app_sound_rate, al = sin(w) / 2.0, a0 = 1.0 + al;
            s_mb.b0[b] = (float)(al / a0), s_mb.b2[b] = (float)(-al / a0);
            s_mb.a1[b] = (float)(-2.0 * cos(w) / a0), s_mb.a2[b] = (float)((1.0 - al) / a0);
        }
        s_mb.ready = 1;
    }
    float e[MB_BANDS] = {0};
    for (int i = 0; i < frames; i++) {
        const float x = ((float)lr[2 * i] + (float)lr[2 * i + 1]) * (1.0f / 65536.0f);
        for (int b = 0; b < MB_BANDS; b++) {   /* (transposed direct form II; b1 is 0) */
            const float y = s_mb.b0[b] * x + s_mb.z1[b];
            s_mb.z1[b] = -s_mb.a1[b] * y + s_mb.z2[b];
            s_mb.z2[b] = s_mb.b2[b] * x - s_mb.a2[b] * y;
            e[b] += y * y;
        }
    }
    for (int b = 0; b < MB_BANDS; b++)
        s_mb.e[b] += e[b];
    s_mb.n += (uint32_t)frames;
    s_mb.ns += mb_now_ns() - t0;
}
/* the bands' levels since the last read (once a frame), low to high, 0 .. 1: each band against its own average of the
 * last seconds (MB_AVERAGE_S), as a track's bands differ by 10 dB and tracks by more: 0.45 at its average, 1 at
 * MB_SWING_DB over it. Silence (under -70 dB of full scale): 0, the average kept */
#define MB_AVERAGE_S 4.0
#define MB_SWING_DB 8.0
static double s_mb_avg[MB_BANDS] = {-30, -30, -30, -30};
void app_sound_music_levels(float out[4])
{
    const double k = 1.0 - exp(-1.0 / (60.0 * MB_AVERAGE_S));
    double e[MB_BANDS];
    hm_lock();   /* (fed on the device's thread when the host's music plays there: host_mix) */
    const uint32_t n = s_mb.n;
    for (int b = 0; b < MB_BANDS; b++)
        e[b] = s_mb.e[b], s_mb.e[b] = 0;
    s_mb.n = 0;
    hm_unlock();
    for (int b = 0; b < MB_BANDS; b++) {
        const double rms = n ? sqrt(e[b] / n) : 0.0;
        const double db = rms > 1e-9 ? 20.0 * log10(rms) : -120.0;
        double u = 0;
        if (db > -70.0) {
            s_mb_avg[b] += (db - s_mb_avg[b]) * k;
            u = 0.45 + 0.55 * (db - s_mb_avg[b]) / MB_SWING_DB;
        }
        out[b] = (float)(u < 0 ? 0 : u > 1 ? 1 : u);
    }
    static int log_on = -1;   /* APP_MUSIC_LOG=1 (app_music.c): the levels read, once a second of reads */
    if (log_on < 0)
        log_on = getenv("APP_MUSIC_LOG") != NULL;
    if (log_on && s_mb.reads % 60 == 0)
        app_say("sound: the music's band levels read %u: %.2f %.2f %.2f %.2f from %u samples (their averages %.1f %.1f %.1f "
                "%.1f dB)", s_mb.reads, out[0], out[1], out[2], out[3], n, s_mb_avg[0], s_mb_avg[1], s_mb_avg[2], s_mb_avg[3]);
    if (++s_mb.reads % 1800 == 0) {
        app_say("sound: the music's band levels: %.4f ms a read on average over the last 1800 (the filters' time)", s_mb.ns / 1800 / 1e6);
        s_mb.ns = 0;
    }
}

/* The program's output level (app_races.h: a course switch behind the menu): the old race's sound fades out over the
 * camera's orbit and the new race's in after the cut. The process's, not a race's. At 1 the game's sound is untouched */
static float s_out = 1, s_out_to = 1, s_out_step;
/* Piconet TV's hold (app_sound_fade_hold): the game's sound out and kept out; the fades asked meanwhile only noted */
static int s_out_held;
static float s_out_want = 1;
static int s_out_said = -1;   /* (the hold's level said once it reached 0: the frames out at that sample) */
static void out_set(float to, double seconds)
{
    s_out_to = to < 0 ? 0 : to > 1 ? 1 : to;
    s_out_step = seconds > 0 ? (float)(1.0 / (seconds * app_sound_rate)) : 1.0f;
}
void app_sound_fade(float to, double seconds)
{
    if (s_out_held) {   /* (held: what the world changes ask is what comes when the hold ends) */
        s_out_want = to < 0 ? 0 : to > 1 ? 1 : to;
        return;
    }
    out_set(to, seconds);
}
/* Piconet TV (the owner, 2026-12-03: "Piconet TV should mute the game audio when the results screen shows up. Crossfade
 * works."): at a watched race's end (app_music.c, the TV's bag in over the same time) the game's whole sound, the race's
 * engines, effects, voices and its own results music, goes out over `seconds` through this same output level, and stays
 * out whatever the world changes after it ask (the way back's fades, the demo race's cut, a course switch of the demo):
 * nothing of a race is heard under the TV's pages. `on` 0: the hold ends (the next race shown), the level to what was
 * asked meanwhile (1 when nothing asked) over `seconds`. The host's decks (the bag) are mixed after this level, never
 * held. A player's game never holds: its output is as before. */
void app_sound_fade_hold(int on, double seconds)
{
    if (on == s_out_held)
        return;
    if (on) {
        s_out_want = s_out_to;
        s_out_held = 1, s_out_said = 0;
        out_set(0, seconds);
        app_say("sound: Piconet TV: the game's sound out over %.2f s from %.2f, held out until the next race is shown",
                seconds, s_out);
        return;
    }
    s_out_held = 0, s_out_said = -1;
    out_set(s_out_want, seconds);
    app_say("sound: Piconet TV: the game's sound back: %.2f -> %.2f over %.2f s", s_out, s_out_to, seconds);
}
int app_sound_fade_held(void) { return s_out_held; }
static void out_level(int16_t *lr, int frames)
{
    for (int i = 0; i < frames; i++) {
        s_out = s_out < s_out_to ? fminf(s_out + s_out_step, s_out_to) : fmaxf(s_out - s_out_step, s_out_to);
        lr[2 * i] = (int16_t)lrintf((float)lr[2 * i] * s_out);
        lr[2 * i + 1] = (int16_t)lrintf((float)lr[2 * i + 1] * s_out);
    }
}

/* The live fade (app_races.c): the outgoing race races on behind the new one and is heard falling, mixed into the shown
 * race's output (its own lists, at its own fields, into this ring with its gain applied; the shown race's sound_out adds
 * what the ring holds). The new race's own sound comes up over the same time (app_sound_fade). A track the picker named
 * is mixed after both, untouched (decks_mix). The process's, not a race's. */
enum { LF_RING = 8192 };
static int16_t s_lf[2 * LF_RING];
static unsigned s_lf_r, s_lf_w;       /* (frames; the ring's read and write counts) */
static float s_lf_gain, s_lf_step;    /* the outgoing race's level and its fall a sample */
static int s_lf_on;
static unsigned s_lf_gen;             /* (the renderer's way) a fade's start: the device's thread takes the ring from here */
extern int app_races_fading(void);    /* app_races.c: the running race is a live fade's outgoing one */
static int lf_outgoing(void) { return s_lf_on && app_race_background && app_races_fading(); }
void app_sound_live_fade(double seconds)
{
    s_lf_on = 1, s_lf_gain = s_out;
    if (s_sdl.stream)   /* (the device's thread reads the ring: it starts at the writer's place) */
        __atomic_add_fetch(&s_lf_gen, 1, __ATOMIC_ACQ_REL);
    else
        s_lf_r = s_lf_w = 0;
    /* (its fall ends a little before the picture's: the last part of a fade draws it no more, app_races.c FADE_STOP) */
    s_lf_step = seconds > 0 ? (float)(1.0 / (0.8 * seconds * app_sound_rate)) : 1.0f;
    s_out = 0;   /* (the new race's own sound from silence, up over the fade) */
    app_sound_fade(1, seconds);
}
/* (the log's proof of the fade's outgoing race: what its own lists gave, from the exact mixer's frames, and what the
 * device's thread mixed of the ring) */
static struct { uint64_t frames, lists; double sq; int peak; } s_lf_said;
static uint64_t s_lfd_mixed;   /* (the device's thread's frames mixed, atomic) */
static void lf_take(const int16_t *lr, int frames)
{
    if (!s_lf_said.lists)
        __atomic_store_n(&s_lfd_mixed, 0, __ATOMIC_RELEASE);
    s_lf_said.lists++, s_lf_said.frames += (uint64_t)frames;
    for (int i = 0; i < 2 * frames; i++) {
        s_lf_said.sq += (double)lr[i] * lr[i];
        s_lf_said.peak = abs(lr[i]) > s_lf_said.peak ? abs(lr[i]) : s_lf_said.peak;
    }
    unsigned w = s_lf_w;
    for (int i = 0; i < frames && w - __atomic_load_n(&s_lf_r, __ATOMIC_ACQUIRE) < LF_RING; i++) {
        s_lf_gain = fmaxf(s_lf_gain - s_lf_step, 0);
        const unsigned at = w++ % LF_RING;
        s_lf[2 * at] = (int16_t)lrintf((float)lr[2 * i] * s_lf_gain);
        s_lf[2 * at + 1] = (int16_t)lrintf((float)lr[2 * i + 1] * s_lf_gain);
    }
    __atomic_store_n(&s_lf_w, w, __ATOMIC_RELEASE);
    if (s_lf_gain <= 0) {
        s_lf_on = 0;
        app_say("sound: the live fade: the outgoing race's own sound (the exact mixer's frames, its %llu lists: %llu "
                "frames at the game's rate, %.0f ms; their level %.1f dBFS, peak %d) fell to nothing; %s %llu frames of it "
                "so far", (unsigned long long)s_lf_said.lists, (unsigned long long)s_lf_said.frames,
                1000.0 * (double)s_lf_said.frames / app_sound_rate,
                s_lf_said.frames ? 10.0 * log10(s_lf_said.sq / (2.0 * (double)s_lf_said.frames) / (32768.0 * 32768.0) + 1e-30) : -300.0,
                s_lf_said.peak, s_sdl.stream ? "the device's thread mixed, resampled to the stream's rate," :
                "no device open: nothing mixed,", (unsigned long long)(s_sdl.stream ?
                __atomic_load_n(&s_lfd_mixed, __ATOMIC_ACQUIRE) : 0));
        memset(&s_lf_said, 0, sizeof s_lf_said);
    }
}
/* (the device's thread, the renderer's way) the outgoing race's falling lists, from the game's 32,028 Hz to the
 * stream's rate (nax/resample.h), mixed into the pull; started once 48 ms are in the ring, stopped when it runs dry */
static nax_resampler s_lf_rs;
static struct { unsigned gen, r, avail; int on; } s_lfd;
static void lf_pull(void *user, int16_t lr2[2])
{
    (void)user;
    if (s_lfd.avail == 0) {
        lr2[0] = lr2[1] = 0;
        return;
    }
    const unsigned at = s_lfd.r++ % LF_RING;
    s_lfd.avail--;
    lr2[0] = s_lf[2 * at], lr2[1] = s_lf[2 * at + 1];
}
static void lf_mix_dev(int16_t *lr, int frames)
{
    const unsigned gen = __atomic_load_n(&s_lf_gen, __ATOMIC_ACQUIRE);
    if (!gen || !s_lf_tab)
        return;
    const unsigned w = __atomic_load_n(&s_lf_w, __ATOMIC_ACQUIRE);
    if (gen != s_lfd.gen) {   /* a new fade: from the writer's place */
        s_lfd.gen = gen, s_lfd.r = __atomic_load_n(&s_lf_r, __ATOMIC_ACQUIRE), s_lfd.on = 0;
        nax_resampler_reset(&s_lf_rs, s_lf_tab);
    }
    s_lfd.avail = w - s_lfd.r;
    if (!s_lfd.on) {
        if (s_lfd.avail < 1536)
            return;
        s_lfd.on = 1;
    }
    int i = 0;
    for (; i < frames; i++) {
        if (s_lfd.avail == 0) {
            s_lfd.on = 0;
            break;
        }
        float o[2];
        nax_resampler_step(&s_lf_rs, lf_pull, NULL, o);
        lr[2 * i] = clip16((float)lr[2 * i] + o[0]);
        lr[2 * i + 1] = clip16((float)lr[2 * i + 1] + o[1]);
    }
    __atomic_add_fetch(&s_lfd_mixed, (uint64_t)i, __ATOMIC_RELAXED);
    __atomic_store_n(&s_lf_r, s_lfd.r, __ATOMIC_RELEASE);
}
static void lf_mix(int16_t *lr, int frames)
{
    for (int i = 0; i < frames && s_lf_r != s_lf_w; i++) {
        const unsigned at = s_lf_r++ % LF_RING;
        lr[2 * i] = clip16((float)lr[2 * i] + s_lf[2 * at]);
        lr[2 * i + 1] = clip16((float)lr[2 * i + 1] + s_lf[2 * at + 1]);
    }
}

/* ---- the sound path's own numbers (app_music.h app_sound_said; the driver's state "sound", app_driver.c) ----
 * Published from the heard race's output (sound_out, never a background race's) for a reader on any thread: the music's
 * two gains as the mixer has them now (the game's music voices: Music Volume, Music On / Off and the course music's
 * hand-over; the host's players), the other voices' (the sound effects, the menus' gate), the music voices in the last
 * list, the first music voice's continuity (s_mlg) and the level of what is handed to the device (the RMS over the last
 * quarter second, of full scale: before the device's own gain, Master Volume, so a muted test hears it the same). */
static struct {
    int music_on, voices, track, deck_heard;
    float music, host_music, effects, level, deck_s;
    float game_level, game_out;   /* (said_game's) */
    uint64_t frames_out;
    uint64_t played, lists;
    uint32_t stalls, jumps;
} s_said;
static int s_said_lock;              /* (a spin over a copy: the reader is the game's thread, once a state request) */
static double s_said_sq;
static int s_said_n;
/* the shown race's own numbers (its mixer's gains, its music voices, its music player): its instance's (SIM_INST), so
 * read on the game's thread, list by list: on the device's thread they would be another instance's (rel-075: with a
 * device open the TV's test read the game's music gain at 1 after the race's end, the shown race's being 0) */
static void said_race(void)
{
    while (__atomic_exchange_n(&s_said_lock, 1, __ATOMIC_ACQUIRE))
        ;
    s_said.music_on = app_sound_music_on();
    s_said.music = (float)(((int64_t)s_mx_music * s_gm) >> 15) / 32768.0f;
    s_said.effects = (float)(((int64_t)s_rs_gain * s_mx_effects) >> 15) / 32768.0f;
    s_said.voices = s_rs_matched;
    s_said.track = s_mlg.track, s_said.played = s_mlg.played, s_said.lists = s_mlg.lists;
    s_said.stalls = s_mlg.stalls_all, s_said.jumps = s_mlg.jumps_all;
    __atomic_store_n(&s_said_lock, 0, __ATOMIC_RELEASE);
}
static void said_take(const int16_t *lr, int frames)
{
    if (!s_sdl.stream)   /* (no device: this is the game's thread; with one, sound_out_rnd says them) */
        said_race();
    for (int i = 0; i < frames; i++)
        s_said_sq += (double)lr[2 * i] * lr[2 * i] + (double)lr[2 * i + 1] * lr[2 * i + 1];
    s_said_n += frames;
    const int window = (int)(app_sound_rate / 4);
    float level = -1;
    if (s_said_n >= (window > 0 ? window : 8000)) {
        level = (float)(sqrt(s_said_sq / (2.0 * s_said_n)) / 32768.0);
        s_said_sq = 0, s_said_n = 0;
    }
    int deck = -1;
    for (int d = 0; d < DECKS && deck < 0; d++)
        if (deck_heard(&s_dk[d]))
            deck = d;
    while (__atomic_exchange_n(&s_said_lock, 1, __ATOMIC_ACQUIRE))
        ;
    s_said.host_music = s_hm_vol;
    s_said.deck_heard = deck >= 0;
    s_said.deck_s = deck >= 0 ? (float)app_sound_deck_played(deck) : 0;
    if (level >= 0)
        s_said.level = level;
    __atomic_store_n(&s_said_lock, 0, __ATOMIC_RELEASE);
}
/* the game's own part of what is heard (the shown race's sound after the output level, before the host's decks): its RMS
 * over the last quarter second, and the frames heard since the start (the --wav file's frames, when one is written) */
static uint64_t s_frames_out;
static double s_game_sq;
static int s_game_n;
static void said_game(const int16_t *lr, int frames)
{
    for (int i = 0; i < frames; i++)
        s_game_sq += (double)lr[2 * i] * lr[2 * i] + (double)lr[2 * i + 1] * lr[2 * i + 1];
    s_game_n += frames;
    s_frames_out += (uint64_t)frames;
    const int window = (int)(app_sound_rate / 4);
    if (s_game_n < (window > 0 ? window : 8000))
        return;
    const float level = (float)(sqrt(s_game_sq / (2.0 * s_game_n)) / 32768.0);
    s_game_sq = 0, s_game_n = 0;
    while (__atomic_exchange_n(&s_said_lock, 1, __ATOMIC_ACQUIRE))
        ;
    s_said.game_level = level, s_said.game_out = s_out;
    s_said.frames_out = s_frames_out;
    __atomic_store_n(&s_said_lock, 0, __ATOMIC_RELEASE);
}
uint64_t app_sound_frames_out(void) { return s_frames_out; }
void app_sound_said_get(app_sound_said *o)
{
    while (__atomic_exchange_n(&s_said_lock, 1, __ATOMIC_ACQUIRE))
        ;
    o->music_on = s_said.music_on, o->music = s_said.music, o->host_music = s_said.host_music, o->effects = s_said.effects;
    o->level = s_said.level, o->music_voices = s_said.voices, o->music_track = s_said.track;
    o->music_played = s_said.played, o->music_lists = s_said.lists, o->music_stalls = s_said.stalls;
    o->music_jumps = s_said.jumps, o->deck_heard = s_said.deck_heard, o->deck_s = s_said.deck_s;
    o->game_level = s_said.game_level, o->game_out = s_said.game_out, o->frames_out = s_said.frames_out;
    o->game_held = s_out_held;
    __atomic_store_n(&s_said_lock, 0, __ATOMIC_RELEASE);
}

/* The host's music over the game's sound, in place: the music engine's decks, the music's band levels' feed (before
 * Feather and the player's volume), the Garage's Feather over both (the game's sound down by its level), the lobby's
 * tone over all of it, and the numbers a test reads (app_sound_said). On the device's thread at its pull
 * (s_hm_on_device), else in the game's lists (sound_out). */
static void host_mix(int16_t *lr, int frames)
{
    const uint64_t over0 = s_host_over;
    hm_lock();
    const int decks = decks_heard();
    if (decks || hm_heard(&s_fe) || tone_heard() || laugh_heard())
        s_host_frames += (uint64_t)frames;
    hm_volume_step(frames, decks || hm_heard(&s_fe));
    if (decks)
        decks_mix(lr, frames);
    mb_feed(lr, frames);
    if (hm_heard(&s_fe))
        feather_mix(lr, frames);
    hm_unlock();
    if (tone_heard())
        tone_mix(lr, frames);
    if (laugh_heard())
        laugh_mix(lr, frames);
    said_take(lr, frames);
    if (s_host_over != over0) {   /* (fidelity-1: a moment over full scale: 100 ms after the last) */
        if (s_host_at - s_host_last_over >= (uint64_t)(0.1 * s_dev_rate) || s_host_last_over == (uint64_t)1 << 62)
            s_host_moments++;
        s_host_last_over = s_host_at;
    }
    s_host_at += (uint64_t)frames;
}

/* the output level's ramp (out_level) without samples: the renderer applies the level itself */
static void out_advance(int frames)
{
    const float d = s_out_step * (float)frames;
    s_out = s_out < s_out_to ? fminf(s_out + d, s_out_to) : fmaxf(s_out - d, s_out_to);
}
/* sound_out with the renderer: the game's lists are silent (the control step); what the program does per list */
static void sound_out_rnd(const int16_t *lr_game, int frames)
{
    out_advance(frames);
    snd_rnd_level(s_out);
    said_race();
    if (s_out_said == 0 && s_out <= 0) {   /* (Piconet TV's hold: the game's sound out, said once) */
        extern uint64_t app_frame_number(void);   /* app_main.c */
        s_out_said = 1;
        /* (the game's frame too: the level steps with the game's lists, which follow its frames; the mix's frames are
         * the device's, which go on through a long frame of the game) */
        app_say("sound: Piconet TV: the game's sound is out (level 0) at the mix's frame %llu (frame %llu)",
                (unsigned long long)s_frames_out, (unsigned long long)app_frame_number());
    }
    if (s_wav && !wav_by_renderer()) {   /* (the lists are the control step's: silent) */
        fwrite(lr_game, 4, (size_t)frames, s_wav);
        s_wav_frames += (uint64_t)frames;
    }
    if (!s_hm_on_device) {
        hm_lock();
        hm_volume_step(frames, 0);
        hm_unlock();
    }
    snd_rnd_say();
    extern int app_frame_unshown, app_start_hold;   /* app_main.c */
    if (s_cap.push)
        fprintf(s_cap.push, "%.2f,%d,%d\n", sound_now_ms(), frames, !app_frame_unshown);
    device_late_check();
    sound_log();
    if (s_sdl.stream && !s_dev_resumed && !app_start_hold && s_sound_begun) {
        s_sdl.resume(s_sdl.stream);
        s_dev_resumed = 1, snd_rnd_device(1);
        if (app_verbose || s_cap.wav)
            app_say("sound: the device starts (the renderer)");
    }
}

static void sound_out(const int16_t *lr_game, int frames)
{
    if (app_race_background) {   /* a background race is never heard (app_races.h), but a live fade's outgoing one */
        if (s_lf_on && app_races_fading())
            lf_take(lr_game, frames);
        return;
    }
    if (s_sdl.stream) {
        sound_out_rnd(lr_game, frames);
        return;
    }
    /* no device (a muted run, none could open, the first lists before it opens): the game's lists (silent but where a
     * mix of the game's is wanted: sound_ctl_wanted) for the WAV's fallback and the test's numbers, and the host's
     * music on the game's clock */
    int16_t mixed[2 * 4096];
    const int16_t *lr = lr_game;
    /* the host's music here, on the game's clock, only with no device to play it (or a --wav file: s_hm_on_device) */
    const int host = !s_hm_on_device && (decks_heard() || hm_heard(&s_fe) || tone_heard() || laugh_heard());
    const int fade = s_out != 1 || s_out_to != 1;
    const int outgoing = s_lf_r != s_lf_w;
    if ((fade || outgoing || host) && frames <= 4096) {
        /* the game's sound through the switch's fade, then the host's music (host_mix: never faded by a switch) */
        memcpy(mixed, lr_game, (size_t)frames * 4);
        if (fade)
            out_level(mixed, frames);
        if (outgoing)
            lf_mix(mixed, frames);   /* (the outgoing race of a live fade, at its own falling level) */
        said_game(mixed, frames);
        lr = mixed;
    } else
        said_game(lr_game, frames);
    if (s_out_said == 0 && s_out <= 0) {   /* (Piconet TV's hold: the game's sound out, said once) */
        extern uint64_t app_frame_number(void);   /* app_main.c */
        s_out_said = 1;
        app_say("sound: Piconet TV: the game's sound is out (level 0) at the mix's frame %llu (frame %llu)",
                (unsigned long long)s_frames_out, (unsigned long long)app_frame_number());
    }
    if (!s_hm_on_device) {
        if (lr == mixed)
            host_mix(mixed, frames);
        else {   /* (nothing of the host's heard, or a list over 4096 frames) */
            hm_lock();
            hm_volume_step(frames, 0);
            mb_feed(lr, frames);
            hm_unlock();
            said_take(lr, frames);
        }
    }
    if (s_wav && !wav_by_renderer()) {
        fwrite(lr, 4, (size_t)frames, s_wav);   /* host order: the WAV's little-endian on x86-64 */
        s_wav_frames += (uint64_t)frames;
    }
    if (!s_sdl.tried)
        sdl_open();   /* (opened: the next list goes to the renderer, sound_out_rnd) */
}

/* ---- CRI's server threads ----
 * The ADX middleware's set-up (fn_8004E9xx) makes four threads on the state block at 0x8017E980 (a thread record and
 * a running word each, counted fields): prio 12 the V-sync server (fn_8004E8F8: each field svm_exec_svr(2), then,
 * with +0xCA0 clear, it resumes the main server and calls the user's callback 0x8012B930 with its word +4), prio 14
 * the file server (fn_8004E8A0: each field svm_exec_svr(4)), prio 24 the main server (fn_8004E7D4: svm_exec_svr(6)
 * until it has nothing left, then the callback, then it suspends itself), prio 8 a counter that spins while its
 * word is 1 (fn_8004E9A8: the CPU-load meter; never resumed). Natively the frame loop runs those bodies where the
 * console's scheduler would: the main server while the game thread (prio 16) waits for the field, as it is the only
 * ready thread then; at the field the V-sync server, then the file server, before the game thread goes on. Without
 * them the ADX streams never left their header stage (ADXT stat 1) and the course intro (fn_1_391F0) waited for its
 * stream for ever. */
#define CRI_STATE 0x8017E980u
#define CRI_USER_CB 0x8012B930u
#define CRI_VINT_COUNT 0x80178CB8u
#define CRI_MAIN_RUNS 4096          /* the main server's passes in one wait at most (the field ends the wait) */
static SIM_INST int s_cri_main_ready = 1;    /* the main server is resumed (OSResumeThread at the set-up, then each field) */

static void cri_user_callback(void)
{
    const uint32_t cb = app_r32(CRI_USER_CB);
    if (cb)
        ((void (*)(uint32_t))sim_fn_host(cb))(app_r32(CRI_USER_CB + 4));
}
static uint32_t cri(uint32_t off) { return app_r32(CRI_STATE + off); }
static void cri_count(uint32_t off) { app_w32(CRI_STATE + off, cri(off) + 1); }

/* one pass of the main server's loop (fn_8004E7D4): 1 when it suspended itself */
static int cri_main_pass(void)
{
    cri_count(0x1C);
    if (((int (*)(void))sim_fn_host(0x80058C94u))() == 0 || cri(0xC) == 1) {
        if (cri(0xC) == 1)
            app_w32(CRI_STATE + 0xC, 0);   /* OSSetThreadPriority to the configured one: one thread natively */
        cri_user_callback();
        s_cri_main_ready = 0;              /* OSSuspendThread(itself) */
        return 1;
    }
    return 0;
}

void app_cri_wait(void)
{
    if (!s_cri_main_ready || cri(0xCA4) != 1)
        return;
    for (int n = 0; n < CRI_MAIN_RUNS; n++)
        if (cri_main_pass())
            return;
}

void app_cri_field(void)
{
    if (cri(0xC9C) == 1) {
        app_w32(CRI_VINT_COUNT, app_r32(CRI_VINT_COUNT) + 1);
        cri_count(0x14);
        ((int (*)(void))sim_fn_host(0x80058E44u))();
        if (cri(0xCA0) == 0) {
            s_cri_main_ready = 1;              /* OSResumeThread(the main server) */
            cri_user_callback();
        }
    }
    if (cri(0xC94) == 1) {
        cri_count(0x18);
        ((int (*)(void))sim_fn_host(0x80058DB4u))();
    }
}

/* CRI's end (fn_8004E4DC, ADXM's finish: the game's reset fn_1_D3474 reaches it through fn_1_A02F0) clears a server's
 * running word and resumes its thread until its done word is set: the main server (fn_8004E7D4, raised to priority 1:
 * `while (+0xCA4 == 1) ...; +0xCA0 = 1`) and the load meter (fn_8004E9A8: `while (+0xCAC == 1) ...; +0xCA8 = 1`). On
 * the console the resumed thread, above the game thread, runs at once, finds its word cleared and ends. Natively the
 * threads never run (their bodies run in the frame loop above), so the finish spun for ever. Here a resume of one of
 * them with its running word cleared runs its entry now: it returns at once with its done word set. While the word is
 * 1 (all of normal play) nothing changes. Answer: 1 when the entry ran. */
int app_cri_resume(uint32_t entry)
{
    uint32_t run_word;
    /* The main server's "now" (fn_8004E9D8, svm's executor for server 6, which the movie player calls at its start and
     * its stop): +0xC set to 1, the thread raised to the lock priority and resumed until +0xC is 0 again. On the
     * console the resumed thread runs at once, above the game thread: one pass of its loop (the servers' work, then
     * +0xC seen: cleared, the callback, it suspends itself). Natively the pass runs here. Before, the resume ran
     * nothing: fn_8004E9D8 spun its 200 000 000 resumes (a second's stall at the movie's start), then called svm's
     * error (fn_800595A4), and at the movie's end that error reached the player's freed handle and the program
     * stopped (2026-11-19). */
    if (entry == 0x8004E7D4u && cri(0xCA4) == 1 && cri(0xC) == 1) {
        cri_main_pass();
        return 1;
    }
    if (entry == 0x8004E7D4u)
        run_word = 0xCA4;
    else if (entry == 0x8004E9A8u)
        run_word = 0xCAC;
    else
        return 0;
    if (cri(run_word) == 1)
        return 0;
    ((void (*)(void))sim_fn_host(entry))();
    return 1;
}

/* a race's sound buffers, at its free (app_races.c: its state is the loaded one) */
void app_sound_race_free(void)
{
    snd_rec_race_free();
    if (s_nax)
        nax_destroy(s_nax);
    s_nax = 0;
    sim_os_pages_free(app_aram, ARAM_SIZE);
    app_aram = 0;
}
