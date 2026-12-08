/* sim_sdk.c: what the race step reaches outside the sim and has a plain native meaning (the study's boundary table,
 * native-runner-study.md 1.4; tables/crossings.tsv). Everything else outside the sim stays a loud stub (mklink.py).
 *
 *   cache maintenance (DCFlushRange, DCFlushRangeNoSync, DCInvalidateRange): nothing to do in one coherent memory
 *   the locked cache's DMA (LCLoadBlocks, LCStoreBlocks): a copy of 32-byte blocks, done at once (the game waits for
 *       the queue before it reads the result: fn_8000B8AC, a no-op natively)
 *   sound requests (fn_1_A2D84 sound_play, fn_1_A2DF4 and the rest of sound.c the step calls) and the effects'
 *       spark requests (fn_1_68B6C, fn_1_694A4): OUT, a request to the outside that no step reads back. Natively they
 *       are the presentation side's (a request queue, stage 3); the sim drops them, as mute.py drops a re-run step's
 *   the sound driver's command queue (fn_80067344, stopped by stage 0's STOP_FUNCTIONS): OUT, as the requests
 *   interrupts (OSDisableInterrupts, OSRestoreInterrupts): the sim has none; a task runs with them on (1)
 *   OSReport: the game's debug print
 *   the start monitors' picture (ARQPostRequest from fn_1_1049E0 with its request block .bss 0x85814): OUT. During
 *       the countdown the monitors stream their picture from ARAM a frame at a time; the request's callback
 *       (fn_1_106D30) starts the decoder thread fn_1_106CAC, and the flag they share (.bss 0x854C8) is read by no one
 *       else, so no race state reads it back. Natively the presentation side's (stage 3: ARAM is beside the arena);
 *       the sim drops it and the callback does not run. Any other ARAM request stops the step
 *   OSIsThreadTerminated: the SDK's test on the thread block in the arena (OSThread +0x2C8, its state: 0 a detached
 *       thread that has exited, 8 one that is waiting to be joined). The sim runs no threads; the race's start asks it
 *       of the start monitors' decoder thread (fn_1_106B68, .bss 0x85B98), which the recomp's dumps hold exited (state
 *       0, detached) in every frame read. OSCancelThread on a live thread stops the step
 *   DVDGetDriveStatus: 0, the drive idle. The sim reads no disc; the game asks before it releases a load table's
 *       entries (fn_1_467F4 -> fn_8000659C, the disc-error screen's loop, which shows nothing while the drive is idle
 *       and calls the reset check fn_1_D3214 through .sbss 0x801A66E0, as the recomp's playbacks always find it)
 *   OSGetTime: the console's clock, which the race block keeps three times as 64-bit words: R+0x1490 the race's
 *       start (the countdown's start and the race's init fn_1_3A2C4), R+0x14A0 the last frame's time and R+0x1498 the
 *       time spent paused (the frame, fn_1_37AA8). No step reads them: the recomp's values are its emulated clock,
 *       different in every run and on every player's PC, and the races compared stay equal while the native frame
 *       never updates R+0x14A0. The sim's clock is that last frame time, R+0x14A0 as the arena holds it, so a run
 *       depends on the arena alone
 *   OSGetSoundMode: the player's stereo setting, bit 2 of the SRAM copy's flags (Scb 0x8015BFC0 +0x13) as the SDK
 *       reads it; the SDK's lock around the read guards a write to the device, which no step makes (the setting
 *       decides a sound's pan in the view's listener pass, fn_1_A3D5C)
 *
 * Every function here keeps the tree's own declaration (the units declare them alike). The presentation side's
 * stand-ins (the sound requests, the sound driver's queue, the effects' spark requests) are weak: a build that
 * compiles the real ones (stage 3's app closure compiles sound.c) takes those.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include "sim_mem.h"
#include "sim_image.h"

void sim_missing(const char *what);

typedef uint32_t u32;
typedef int32_t s32;
typedef uint8_t u8;
typedef int8_t s8;
typedef float f32;

void DCFlushRange(void *addr, u32 size) { (void)addr, (void)size; }
void DCFlushRangeNoSync(void *addr, u32 size) { (void)addr, (void)size; }
void DCInvalidateRange(void *addr, u32 size) { (void)addr, (void)size; }

/* nBlocks 32-byte blocks; 0 is 128 blocks (the hardware's count field) */
static void blocks(void *dest, const void *src, u32 n)
{
    u32 bytes = (n ? n : 128u) * 32u;
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s)
        for (u32 i = 0; i < bytes; i++)
            d[i] = s[i];
    else
        for (u32 i = bytes; i-- > 0;)
            d[i] = s[i];
}
void LCLoadBlocks(void *dest, void *src, u32 nBlocks) { blocks(dest, src, nBlocks); }
u32 LCStoreBlocks(void *dest, void *src, u32 nBlocks)
{
    blocks(dest, src, nBlocks);
    return 0;
}

void OSReport(const char *format, ...) { (void)format; }

u32 OSDisableInterrupts(void) { return 1; }
u32 OSRestoreInterrupts(u32 level)
{
    (void)level;
    return 1;
}

s32 OSIsThreadTerminated(void *thread)
{
    uint16_t state = sim_ld16((const uint8_t *)thread + 0x2C8);
    return state == 8 || state == 0;
}

void OSCancelThread(void *thread)
{
    (void)thread;
    sim_missing("OSCancelThread: a live thread in the race (sim_sdk.c)");
}

s32 DVDGetDriveStatus(void) { return 0; }

/* CRI ADX's server lock (fn_8004EB00: the race's end music, fn_1_2DF98 -> fn_1_A1588 -> ADXT_Stop, whose units the
 * sim set's tree now holds): one thread runs, so the scheduler's count is kept for the game's pairs and a priority or
 * a resume changes nothing, as app_os.c answers them */
static SIM_INST s32 s_sched_off;
s32 OSDisableScheduler(void) { return s_sched_off++; }
s32 OSEnableScheduler(void) { return s_sched_off--; }
s32 OSSetThreadPriority(void *thread, s32 prio)
{
    (void)thread, (void)prio;
    return 1;
}
s32 OSResumeThread(void *thread)
{
    (void)thread;
    return 1;
}
s32 OSSuspendThread(void *thread)
{
    (void)thread;
    return 0;
}
void OSWakeupThread(void *queue) { (void)queue; }

int64_t OSGetTime(void)
{
    uint32_t r = SIM_BSS(0x3C30) + 0x14A0u;
    return (int64_t)(((uint64_t)sim_ld32(SIM_P(void, r)) << 32) | sim_ld32(SIM_P(void, r + 4u)));
}

u32 OSGetSoundMode(void) { return (sim_ld8(SIM_P(void, 0x8015BFC0u + 0x13u)) & 4u) ? 1u : 0u; }

/* driver.c (a presentation TU), from the countdown's exit fn_1_3A044: fn_1_A8F78 resets the text driver (its status
 * byte, its entry count, its string pointer to the start of its buffer), as fn_1_A9420(0) and fn_1_A96BC do; the
 * same stores, so the arena is the game's whichever side runs it */
__attribute__((weak)) void fn_1_A8F78(void)
{
    sim_st8(SIM_P(void, SIM_BSS(0x6F648)), 0);
    sim_st32(SIM_P(void, SIM_BSS(0x71658)), 0);
    sim_st32(SIM_P(void, SIM_BSS(0x6F648 + 0xC)), SIM_BSS(0x6F658));
}

/* ARAM: the start monitors' picture only (above) */
__attribute__((weak)) void ARQPostRequest(void *request, u32 owner, u32 type, u32 priority, u32 source, u32 dest,
                                          u32 length, void (*callback)(u32))
{
    (void)owner, (void)type, (void)priority, (void)source, (void)dest, (void)length, (void)callback;
    if (request != SIM_P(void, SIM_BSS(0x85814)))
        sim_missing("ARQPostRequest: an ARAM request other than the start monitors' picture (sim_sdk.c)");
}

/* sound.c, called from the step: requests */
__attribute__((weak)) void fn_1_A2D84(u32 a) { (void)a; }
__attribute__((weak)) void fn_1_A2210(u8 cue) { (void)cue; }   /* the countdown's music cue (fn_1_39C60) */
__attribute__((weak)) void fn_1_A2DF4(u32 a, u32 b, u32 c) { (void)a, (void)b, (void)c; }
__attribute__((weak)) void fn_1_A3BD8(s32 a, u32 b) { (void)a, (void)b; }
__attribute__((weak)) void fn_1_A33F0(s32 a, f32 b) { (void)a, (void)b; }
__attribute__((weak)) void fn_1_A358C(s32 a) { (void)a; }
__attribute__((weak)) void fn_1_A3654(u32 a, u32 b) { (void)a, (void)b; }
__attribute__((weak)) void fn_1_A4268(u32 a, u32 b, u8 c, u8 d) { (void)a, (void)b, (void)c, (void)d; }
__attribute__((weak)) void fn_1_A47F4(s32 a, u8 b, u8 c, s8 *d, s8 *e) { (void)a, (void)b, (void)c, (void)d, (void)e; }
__attribute__((weak)) void fn_1_A4BC8(u32 a, u8 b, void *c) { (void)a, (void)b, (void)c; }
__attribute__((weak)) void fn_1_A4F18(u8 a) { (void)a; }
__attribute__((weak)) u32 fn_1_A5594(u32 a, void *b)
{
    (void)a, (void)b;
    return 0;
}

/* sound.c's music, from the race's end (fn_1_2DF98, fn_1_3A330): fn_1_A1588 starts a music track on an ADX handle
 * (sound.c's own volume, fade and track words, then the ADX library's start), ADXT_Stop (the ADX library, main.dol)
 * stops a handle. OUT: the music is the presentation's, and no step reads sound.c's words back */
__attribute__((weak)) void fn_1_A1588(void *h, u8 track) { (void)h, (void)track; }
__attribute__((weak)) void ADXT_Stop(void *h) { (void)h; }
/* sound.c, from the results' init fn_1_3B11C: fn_1_A0C68 stops the sound channels (sound requests and a clear of
 * sound.c's own channel records). OUT, as the requests */
__attribute__((weak)) void fn_1_A0C68(void) {}
/* bitmap.c's pictures, from the results' init fn_1_3B11C: fn_1_48004 loads one of its table (.data 0xFCD4) from the
 * disc into the heap, fn_1_4811C frees one (the results' backdrop and the winner's portrait). OUT: the results screen
 * is the presentation's (the image preloads them for the recomp: sites.py results_3b770 and the two after it), and the
 * sim reads no disc. The table's words and the heap's blocks stay as they were: a comparison of the whole arena
 * would show them (README, "The results phase") */
__attribute__((weak)) void fn_1_48004(s32 index, s32 image) { (void)index, (void)image; }
__attribute__((weak)) void fn_1_4811C(s32 index) { (void)index; }

/* the serial interface (the SDK's SI, main.dol), from PADControlAllMotors (fn_8001D32C) in the rumble's stop
 * fn_1_F7578 (the results' init): the controllers' motors. OUT: the rumble is the presentation's (RumbleMain is
 * skipped) and the sim has no serial interface: every port answers SI_ERROR_NO_RESPONSE (8), a command is dropped */
__attribute__((weak)) u32 SIGetType(s32 channel)
{
    (void)channel;
    return 8u;
}
__attribute__((weak)) void SISetCommand(s32 channel, u32 command) { (void)channel, (void)command; }
__attribute__((weak)) void SITransferCommands(void) {}

/* the sound driver's command queue (main.dol): 0, the command taken */
__attribute__((weak)) s32 fn_80067344(u32 channel, u32 count, u32 event, u32 value)
{
    (void)channel, (void)count, (void)event, (void)value;
    return 0;
}

/* effect_car.c's spark requests from the contact and wall passes */
__attribute__((weak)) void fn_1_68B6C(s8 i, s8 j) { (void)i, (void)j; }
__attribute__((weak)) void fn_1_694A4(s32 id, void *at, void *delta, f32 ratio) { (void)id, (void)at, (void)delta, (void)ratio; }
