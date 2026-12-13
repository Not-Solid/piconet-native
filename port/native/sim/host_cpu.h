/* host_cpu.h: the few processor-specific operations of the host code, one form per host (L-ARM.5; handbook/sim.md
 * "x86-only spots"). Every unit that used an x86 intrinsic for one of these reaches it here instead, so the program
 * builds for x86-64 and AArch64 (Linux arm64, Android) from the same source; tools/x86_sites.py --gate keeps new ones
 * out.
 *   host_pause()            a spin-wait's hint (x86 PAUSE, AArch64 YIELD)
 *   host_ticks()            a cheap monotonic counter for measurements (x86 TSC, AArch64 CNTVCT_EL0): never a clock
 *                           of the race, only of the logs' times
 *   host_fpmode_get/set()   the thread's float mode word (x86 MXCSR, AArch64 FPCR): a thread that runs the game's code
 *                           copies the game thread's mode (ppc_fp.c ppc_fpenv_enter sets it) so its arithmetic is the
 *                           same; the word is opaque, only ever read on one thread and written on another of the same
 *                           host
 *   HOST_UC_PC(uc), HOST_UC_SP(uc)   a signal handler's interrupted pc and stack pointer (ucontext_t *), as lvalues
 *   host_uc_call(uc, fn)    leave a signal handler into fn on the faulting thread: the stack moved 512 bytes down and
 *                           aligned as a call would leave it, the pc at fn (fn never returns)
 *   HOST_HAS_TRAP_FLAG      1 where user code can single-step itself (x86 EFLAGS.TF): the measuring tools' watches
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef HOST_CPU_H
#define HOST_CPU_H
#include <stdint.h>
#if !defined(_WIN32)
#include <signal.h>
#include <ucontext.h>
#endif

#if defined(__x86_64__) || defined(_M_X64)
static inline void host_pause(void) { __builtin_ia32_pause(); }
static inline uint64_t host_ticks(void) { return __builtin_ia32_rdtsc(); }
static inline uint32_t host_fpmode_get(void)
{
    uint32_t v;
    __asm__ volatile("stmxcsr %0" : "=m"(v));
    return v;
}
static inline void host_fpmode_set(uint32_t v) { __asm__ volatile("ldmxcsr %0" : : "m"(v)); }
#define HOST_HAS_TRAP_FLAG 1
#if !defined(_WIN32)
#define HOST_UC_PC(uc) ((uc)->uc_mcontext.gregs[REG_RIP])
#define HOST_UC_SP(uc) ((uc)->uc_mcontext.gregs[REG_RSP])
/* (a call's frame: 16-aligned, then the return address's 8 bytes) */
#define host_uc_call(uc, fn)                                                                                          \
    (HOST_UC_SP(uc) = ((HOST_UC_SP(uc) - 512) & ~(greg_t)15) - 8, HOST_UC_PC(uc) = (greg_t)(uintptr_t)(fn))
#endif
#elif defined(__aarch64__)
static inline void host_pause(void) { __asm__ volatile("yield"); }
static inline uint64_t host_ticks(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}
static inline uint32_t host_fpmode_get(void)
{
    uint64_t v;
    __asm__ volatile("mrs %0, fpcr" : "=r"(v));
    return (uint32_t)v;
}
static inline void host_fpmode_set(uint32_t v)
{
    uint64_t w = v;
    __asm__ volatile("msr fpcr, %0" : : "r"(w));
}
#define HOST_HAS_TRAP_FLAG 0
#if !defined(_WIN32)
#define HOST_UC_PC(uc) ((uc)->uc_mcontext.pc)
#define HOST_UC_SP(uc) ((uc)->uc_mcontext.sp)
/* (AArch64's call leaves sp 16-aligned; the link register is left as it was: fn never returns) */
#define host_uc_call(uc, fn)                                                                                          \
    (HOST_UC_SP(uc) = (HOST_UC_SP(uc) - 512) & ~(uint64_t)15, HOST_UC_PC(uc) = (uint64_t)(uintptr_t)(fn))
#endif
#else
#error "host_cpu.h: x86-64 and AArch64 only"
#endif
#endif
