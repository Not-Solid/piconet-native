/* sim_os.h: what the sim library needs of the operating system, and nothing more (sim_os_posix.c: Linux on
 * x86-64 and AArch64; sim_os_win.c: the same functions on Windows over VirtualAlloc and CreateFile).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_OS_H
#define SIM_OS_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Address space reserved, nothing usable (NULL on failure), aligned to its size (a power of two). The arena's
 * window is 4 GiB at a 4 GiB boundary, so a host pointer into it has its guest address as its low 32 bits
 * (sim_mem.h, "the window's alignment"). */
void *sim_os_reserve(uint64_t size);
/* [p, p + size) made readable and writable, zeroed. 0 on success. */
int sim_os_commit(void *p, uint64_t size);
void sim_os_release(void *p, uint64_t size);
/* A window as sim_os_reserve's whose part [at, at + len) is one block of memory shared by every such window of the
 * process (made, zeroed, at the first call; never freed before the process ends): the same bytes at the same offset in
 * each (sim_arena.h, the presentation part; app/README-instances.md, "The presentation part becomes one shared
 * mapping"). The part is usable at once (no sim_os_commit). NULL on failure. sim_os_release_shared gives it all back. */
void *sim_os_reserve_shared(uint64_t size, uint64_t at, uint64_t len);
void sim_os_release_shared(void *p, uint64_t size, uint64_t at, uint64_t len);
/* Whole pages of the system's, zeroed, for a big host buffer that a race holds and gives back whole at its end (the
 * ARAM, the boot's kept state, the DVD's read buffer: handbook/app.md "A race's host buffers go at its free"): never the C
 * library's heap, which keeps a freed big block for itself (glibc's arenas kept them race after race). NULL on
 * failure. sim_os_pages_free gives them back to the system (size as asked; NULL: nothing). */
void *sim_os_pages(uint64_t size);
void sim_os_pages_free(void *p, uint64_t size);
/* [p, p + size), committed, made read only (a write faults). 0 on success. */
int sim_os_read_only(void *p, uint64_t size);
/* [p, p + size), committed, made readable and writable again, its bytes kept. 0 on success. */
int sim_os_read_write(void *p, uint64_t size);
/* [p, p + size) made inaccessible (any access faults; the rollback worker's arena: its presentation part and hardware
 * page, app/app_worker.cpp). 0 on success. */
int sim_os_no_access(void *p, uint64_t size);
/* Diagnosis counts (app/app_kdiag.cpp prints them; nothing of the race reads them): the fault reporter's vectored
 * handler's calls and its time (Windows; it is asked about every exception that reaches it), and the three calls above
 * with their time. Times in the system's clock ticks: Windows' performance counter, Linux's ns. */
typedef struct sim_os_kd {
    uint64_t calls, ticks, protects, protect_ticks;
} sim_os_kd;
extern sim_os_kd sim_os_kd_counts;
/* The whole file into buf when its size is exactly size; returns the file's size, or -1 when it cannot be read. */
int64_t sim_os_read_file(const char *path, void *buf, uint64_t size);
/* One line to the error stream. */
void sim_os_say(const char *line);
/* sim_ctx_switch (sim_inst.h): the thread's stack bounds become `to`'s (Windows: the TEB's StackBase and StackLimit,
 * `from`'s kept in it first); nothing elsewhere */
struct sim_ctx;
void sim_os_stack_bounds(struct sim_ctx *from, struct sim_ctx *to);
__attribute__((noreturn)) void sim_os_exit(int status);
/* A fault in the window (an access to a part not committed, a loud data stub) reported with its guest address
 * instead of a bare crash; the stubs' names come from names (count entries, each at stub_base + i * 0x100). */
void sim_os_fault_reporter(const uint8_t *bias, uint64_t window, const char *const *names, uint32_t count,
                           uint64_t stub_base);

/* A pointer to a function of another module (a library loaded at run time: Aurora, SDL) is declared with SIM_HOSTCALL:
 * on Windows the program's own functions call each other with SysV's convention (tools/winabi.py) and an indirect
 * call takes it too, but a host library's function takes Windows'. __vectorcall marks such a pointer in the IR
 * (x86_vectorcallcc) and winabi.py turns the mark into Windows' convention (win64cc); nothing on other systems. */
#ifdef _WIN32
#define SIM_HOSTCALL __vectorcall
#else
#define SIM_HOSTCALL
#endif
/* A function of the program that exists only on Windows (so the table winabi.py builds from the SysV signatures has
 * no row of it, and it keeps Windows' convention) whose address goes into a pointer the program itself calls (a hook)
 * is declared with SIM_PROGCALL, and so is the pointer: SysV's convention written on both (sysv_abi), as every other
 * call through a pointer of the program has it. winabi.py fails the build on such a function left unmarked (escapes).
 * Nothing on other systems (SysV is x86-64 Linux's own; AArch64 has one convention). */
#if defined(_WIN32) && defined(__x86_64__)
#define SIM_PROGCALL __attribute__((sysv_abi))
#else
#define SIM_PROGCALL
#endif

/* The program's crash hook (app/app_crash.c), called by the fault reporter once its report's line is written and just
 * before the process ends (Windows: an access violation, illegal instruction, stack overflow or integer division trap
 * the reporter takes, or any exception nobody handled: its EXCEPTION_POINTERS *; Linux: SIGSEGV, SIGBUS or SIGFPE:
 * NULL). Faults handled before the reporter (the rollback worker's, the page guards') never reach it. NULL: none. */
extern void (SIM_PROGCALL *sim_os_crash_hook)(void *exception);

/* Numbers into text for the messages (no printf in the library). */
char *sim_hex32(char *out, uint32_t v);  /* "0x%08X", out has room for 11 */
char *sim_dec(char *out, uint64_t v);    /* out has room for 21 */

#ifdef __cplusplus
}
#endif
#endif
