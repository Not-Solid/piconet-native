/* gfx_sdk.c: what the drawing reaches outside the presentation closure and has a plain native meaning (the link's
 * stubs that a race frame calls: build.sh's link.tsv). Each says what the console's does and why this is the same
 * for the drawing. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#else
#include <execinfo.h>
#endif
#include "sim_arena.h"

typedef uint32_t u32;
typedef int32_t s32;
typedef int64_t s64;

/* The time base (40.5 MHz on the console). The drawing reads it only for its timing words (the frame's GPU time,
 * the late-GPU report) and the waits' timeouts: the host's monotonic clock in the console's ticks. */
static s64 ticks(void)
{
#if defined(_WIN32)
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (s64)(c.QuadPart / f.QuadPart) * 40500000 + (s64)(c.QuadPart % f.QuadPart) * 40500000 / f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (s64)t.tv_sec * 40500000 + (s64)t.tv_nsec * 405 / 10000;
#endif
}


/* One thread natively. The interrupts' state is kept: the GP FIFO's reads (gfx_gpu_run), whose draw-done and token
 * call the SDK's interrupt handlers, run when they come back on, as the console delivers an interrupt then */
void gfx_gpu_run(void);
static s32 s_enabled = 1;
s32 OSDisableInterrupts(void)
{
    const s32 was = s_enabled;
    s_enabled = 0;
    return was;
}
s32 OSEnableInterrupts(void)
{
    const s32 was = s_enabled;
    s_enabled = 1;
    gfx_gpu_run();
    return was;
}
s32 OSRestoreInterrupts(s32 level)
{
    const s32 was = s_enabled;
    s_enabled = level != 0;
    if (s_enabled)
        gfx_gpu_run();
    return was;
}
/* the CPU reading the time is where its waits spin: the GPU has run meanwhile */
s64 OSGetTime(void)
{
    if (s_enabled)
        gfx_gpu_run();
    return ticks();
}
u32 OSGetTick(void) { return (u32)OSGetTime(); }
void OSWakeupThread(void *queue) { (void)queue; }

/* The SDK's interrupt handlers switch the CPU's context around the game's callback (OSClearContext and
 * OSSetCurrentContext on a context of their stack): one native context, nothing to switch. Weak: the native
 * program's OS layer (stage 3a) stands where it is linked. */
__attribute__((weak)) void OSClearContext(void *context) { (void)context; }
__attribute__((weak)) void OSSetCurrentContext(void *context) { (void)context; }

/* The frame's disc check (fn_8000659C) asks the drive's state: 0 (DVD_STATE_END), the drive at rest with no error.
 * Weak: the native program's DVD layer (stage 3a) answers where it is linked. */
__attribute__((weak)) s32 DVDGetDriveStatus(void) { return 0; }

/* Rumble, asked for by the frame's presentation (its PADControlMotor and fn_8001D32C ask SIGetType, outside the sim
 * set): stage 3a's input layer. Here a controller whose type has bit 0x20000000 set, for which both send nothing (no
 * rumble while only drawing). Weak: the native program's serial layer stands where it is linked. */
__attribute__((weak)) u32 SIGetType(u32 channel) { (void)channel; return 0x20000000u; }

/* fn_80009FF4 (main.dol, after PPCMtdec: `sc; blr`): the system call GXFlush makes so the write-gather pipe's last
 * bytes reach memory. The pipe here hands each 32 bytes over as they fill (gfx_dev.c): nothing is left to wait for */
void fn_80009FF4(void) {}

void OSPanic(const char *file, int line, const char *msg, ...)
{
    fprintf(stderr, "gfx: OSPanic %s:%d: %s\n", file ? file : "?", line, msg ? msg : "");
    void *calls[24];
#if defined(_WIN32)
    const int n = (int)RtlCaptureStackBackTrace(0, 24, calls, 0);
#else
    const int n = backtrace(calls, 24);
#endif
    fprintf(stderr, "gfx: OSPanic's callers (host addresses):");
    for (int i = 1; i < n; i++)
        fprintf(stderr, " %p", calls[i]);
    fputc('\n', stderr);
    sim_missing("gfx: the game panicked (OSPanic)");
}

/* A build with GFX_TREE_CFLAGS=-fstack-protector-all (build.sh): a function of the tree wrote past its locals; its
 * return address names it (tools: llvm-symbolizer) */
void __stack_chk_fail(void)
{
    fprintf(stderr, "gfx: a function wrote past its stack frame; it returns to %p\n", __builtin_return_address(0));
    sim_missing("gfx: stack smashing (a local written past its end)");
}

/* The video interface: the native program presents through Aurora (the copy to the display ends a picture,
 * gfx_dev.c), so the retrace waits and the next frame buffer are the loop's pacing (stage 3a), not the drawing's */
void VIWaitForRetrace(void) {}
void VIFlush(void) {}
void VISetBlack(s32 black) { (void)black; }
void VISetNextFrameBuffer(void *fb) { (void)fb; }

/* sound.c (stage 3a's mixer): the requests the drawing makes. Weak, so the program's sound library stands where it
 * is linked; here each does nothing and answers 0 (an answer the drawing uses for no picture: a voice's state) */
#define WEAK __attribute__((weak))
WEAK void fn_1_A02F0(void) {}
WEAK void fn_1_A0AA4(void) {}
WEAK void fn_1_A0C68(void) {}
WEAK void fn_1_A0D20(void) {}
WEAK void fn_1_A1588(u32 a, u32 b) { (void)a, (void)b; }
WEAK u32 fn_1_A1964(u32 a) { (void)a; return 0; }
WEAK u32 fn_1_A1CE8(u32 a) { (void)a; return 0; }
WEAK u32 fn_1_A266C(void) { return 0; }
WEAK void fn_1_A2DC4(u32 a) { (void)a; }
WEAK void fn_1_A2E5C(s32 a, s32 b) { (void)a, (void)b; }
WEAK void fn_1_A2FC8(s32 a, float b) { (void)a, (void)b; }
WEAK void fn_1_A3C78(s32 a, s32 b) { (void)a, (void)b; }
WEAK uint8_t fn_1_A3D5C(u32 a, int8_t *b, int8_t *c, uint8_t *d)
{
    (void)a;
    if (b) *b = 0;
    if (c) *c = 0;
    if (d) *d = 0;
    return 0;
}
WEAK void fn_1_A4C9C(int a, uint8_t b) { (void)a, (void)b; }
WEAK void fn_1_A5244(uint8_t a) { (void)a; }
WEAK void fn_1_A52B0(s32 a) { (void)a; }
WEAK uint8_t fn_1_A5848(void) { return 0; }
WEAK void fn_1_A5858(uint8_t a) { (void)a; }

/* the OS's float to u8 (psq_st through a GQR of type u8, scale 0): Dolphin's quantiser clamps to 0..255 and truncates */
uint8_t __OSf32tou8(float f)
{
    if (f >= 255.0f)
        return 255;
    if (!(f > 0.0f))
        return 0;
    return (uint8_t)(int32_t)f;
}
