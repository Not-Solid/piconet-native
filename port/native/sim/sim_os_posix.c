/* sim_os_posix.c: sim_os.h on Linux (x86-64 and AArch64). Built with the C library's headers when they are there;
 * without them (the AArch64 objects of this PC, which has no AArch64 sysroot) the few calls are declared with the
 * Linux ABI's own values, which are the same on both architectures, and the fault reporter is left out.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_os.h"

#if __has_include(<sys/mman.h>)
#define SIM_OS_HEADERS 1
#define _GNU_SOURCE 1
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__x86_64__)
#include <ucontext.h>
/* glibc's dladdr (dlfcn.h gives it only under _GNU_SOURCE before the first libc header) */
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } sim_dl_info;
int dladdr(const void *addr, sim_dl_info *info);
/* libgcc's unwinder (the program links libgcc_s): the call chain through the signal's frame, by .eh_frame */
struct _Unwind_Context;
typedef int (*sim_unwind_fn)(struct _Unwind_Context *, void *);
int _Unwind_Backtrace(sim_unwind_fn fn, void *arg);
uintptr_t _Unwind_GetIP(struct _Unwind_Context *ctx);
static uint64_t s_chain[24];
static int s_chain_n;
static int chain_step(struct _Unwind_Context *ctx, void *arg)
{
    (void)arg;
    if (s_chain_n >= 24)
        return 5;   /* _URC_END_OF_STACK */
    s_chain[s_chain_n++] = (uint64_t)_Unwind_GetIP(ctx);
    return 0;
}
#endif
#else
#define SIM_OS_HEADERS 0
typedef long ssize_t;
typedef long off_t;
void *mmap(void *, size_t, int, int, int, off_t);
int munmap(void *, size_t);
int mprotect(void *, size_t, int);
int open(const char *, int, ...);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
int close(int);
off_t lseek(int, off_t, int);
int ftruncate(int, off_t);
__attribute__((noreturn)) void _exit(int);
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_SHARED 0x01
#define MAP_PRIVATE 0x02
#define MAP_ANONYMOUS 0x20
#define MAP_NORESERVE 0x4000
#define MAP_FIXED 0x10
#define MAP_FAILED ((void *)-1)
#define O_RDONLY 0
#define SEEK_SET 0
#define SEEK_END 2
#endif

void *sim_os_reserve(uint64_t size)
{
    /* twice the size, then the aligned part kept and the rest given back */
    uint8_t *p = (uint8_t *)mmap(0, (size_t)(2 * size), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if ((void *)p == MAP_FAILED)
        return 0;
    uint8_t *q = (uint8_t *)(((uintptr_t)p + (size - 1)) & ~(uintptr_t)(size - 1));
    if (q > p)
        munmap(p, (size_t)(q - p));
    if (p + 2 * size > q + size)
        munmap(q + size, (size_t)(p + 2 * size - (q + size)));
    return q;
}

int sim_os_commit(void *p, uint64_t size)
{
    /* a fresh anonymous mapping over the part: zeroed, and zeroed again on a second open of the same window */
    void *q = mmap(p, (size_t)size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    return q == p ? 0 : -1;
}

void sim_os_release(void *p, uint64_t size) { munmap(p, (size_t)size); }

void *sim_os_pages(uint64_t size)
{
    void *p = mmap(0, (size_t)size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? 0 : p;
}

void sim_os_pages_free(void *p, uint64_t size)
{
    if (p)
        munmap(p, (size_t)size);
}

/* the shared part: one memory file (memfd_create), mapped MAP_SHARED over the part of each window (glibc declares it
 * only under _GNU_SOURCE, which sim_os.h's own includes come before) */
int memfd_create(const char *name, unsigned int flags);
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 1u
#endif
static int s_shared_fd = -1;
static uint64_t s_shared_len;
void *sim_os_reserve_shared(uint64_t size, uint64_t at, uint64_t len)
{
    if (s_shared_fd < 0) {
        const int fd = memfd_create("sim-shared-part", MFD_CLOEXEC);
        if (fd < 0 || ftruncate(fd, (off_t)len) != 0) {
            if (fd >= 0)
                close(fd);
            return 0;
        }
        s_shared_fd = fd, s_shared_len = len;
    }
    if (len != s_shared_len)
        return 0;
    uint8_t *p = (uint8_t *)sim_os_reserve(size);
    if (!p)
        return 0;
    void *q = mmap(p + at, (size_t)len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, s_shared_fd, 0);
    if (q != (void *)(p + at)) {
        munmap(p, (size_t)size);
        return 0;
    }
    return p;
}

void sim_os_release_shared(void *p, uint64_t size, uint64_t at, uint64_t len)
{
    (void)at, (void)len;
    munmap(p, (size_t)size);
}

sim_os_kd sim_os_kd_counts;
/* (the call and its time counted: sim_os.h sim_os_kd; with no C library headers, the count alone) */
static int protect_counted(void *p, uint64_t size, int how)
{
#if SIM_OS_HEADERS
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const int r = mprotect(p, (size_t)size, how);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    __atomic_fetch_add(&sim_os_kd_counts.protect_ticks,
                       (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec)), __ATOMIC_RELAXED);
#else
    const int r = mprotect(p, (size_t)size, how);
#endif
    __atomic_fetch_add(&sim_os_kd_counts.protects, 1, __ATOMIC_RELAXED);
    return r;
}
int sim_os_read_only(void *p, uint64_t size) { return protect_counted(p, size, PROT_READ); }
int sim_os_read_write(void *p, uint64_t size) { return protect_counted(p, size, PROT_READ | PROT_WRITE); }
int sim_os_no_access(void *p, uint64_t size) { return protect_counted(p, size, PROT_NONE); }

int64_t sim_os_read_file(const char *path, void *buf, uint64_t size)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    off_t end = lseek(fd, 0, SEEK_END);
    if (end < 0 || (uint64_t)end != size) {
        close(fd);
        return end < 0 ? -1 : (int64_t)end;
    }
    lseek(fd, 0, SEEK_SET);
    uint64_t got = 0;
    while (got < size) {
        ssize_t n = read(fd, (uint8_t *)buf + got, (size_t)(size - got));
        if (n <= 0)
            break;
        got += (uint64_t)n;
    }
    close(fd);
    return got == size ? (int64_t)size : -1;
}

void sim_os_say(const char *line)
{
    size_t n = 0;
    while (line[n])
        n++;
    (void)!write(2, line, n);
    (void)!write(2, "\n", 1);
}

/* a coverage build (build.sh SIM_COVERAGE=1) links clang's profile runtime: a stop writes the counts first, so a
 * run that ends on sim_missing or a fault still says what it executed (weak: absent in every other build) */
extern int __llvm_profile_write_file(void) __attribute__((weak));
static void write_profile(void)
{
    if (__llvm_profile_write_file)
        (void)__llvm_profile_write_file();
}

void sim_os_exit(int status)
{
    write_profile();
    _exit(status);
}

char *sim_hex32(char *out, uint32_t v)
{
    static const char d[] = "0123456789ABCDEF";
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 8; i++)
        out[2 + i] = d[(v >> (28 - 4 * i)) & 15];
    out[10] = 0;
    return out;
}

char *sim_dec(char *out, uint64_t v)
{
    char t[21];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    for (int i = 0; i < n; i++)
        out[i] = t[n - 1 - i];
    out[n] = 0;
    return out;
}

void (*sim_os_crash_hook)(void *exception);   /* sim_os.h: the program's (app_crash.c), last */

#if SIM_OS_HEADERS
static const uint8_t *s_bias;
static uint64_t s_window, s_stub_base;
static const char *const *s_names;
static uint32_t s_count;

static void on_fault(int sig, siginfo_t *info, void *ctx)
{
    const uint8_t *at = (const uint8_t *)info->si_addr;
    char h[11], line[800];
    size_t n = 0;
#define PUT(s) for (const char *p_ = (s); *p_ && n < sizeof line - 1; ) line[n++] = *p_++
    /* the arena running now (a course switch's cut frees the old one, which s_bias may still name), else the first */
    extern __thread uint8_t *ppc_mem_bias;
    const uint8_t *bias = ppc_mem_bias && at >= ppc_mem_bias && (uint64_t)(at - ppc_mem_bias) < s_window ? ppc_mem_bias : s_bias;
    const uint8_t *sbias = ppc_mem_bias ? ppc_mem_bias : s_bias;
    PUT(sig == SIGBUS ? "sim: bus error" : sig == SIGFPE ? "sim: arithmetic trap (an integer division by 0, or of the least int by -1: the console's divw gives a value there, x86 traps)" : "sim: memory fault");
    if (sig == SIGFPE) {
    } else if (at >= bias && (uint64_t)(at - bias) < s_window) {
        PUT(" at guest address ");
        PUT(sim_hex32(h, (uint32_t)(at - bias)));
        PUT(" (not a committed part of the arena: sim_arena.h)");
        if (bias != ppc_mem_bias)
            PUT(" of an arena not running now (a race freed at a cut?)");
    } else if ((uint64_t)(uintptr_t)at >= s_stub_base && (uint64_t)(uintptr_t)at < s_stub_base + (uint64_t)s_count * 0x100u) {
        PUT(" in the data stub of ");
        PUT(s_names[((uint64_t)(uintptr_t)at - s_stub_base) / 0x100u]);
        PUT(": a global the generated tree has not placed in the arena yet (README, the memory rule, item 6)");
    } else {
        PUT(" at host address ");
        PUT(sim_hex32(h, (uint32_t)((uint64_t)(uintptr_t)at >> 32)));
        PUT(sim_hex32(h, (uint32_t)(uintptr_t)at) + 2);
    }
#if defined(__x86_64__)
    /* where: the faulting instruction and the words on the stack that look like return addresses into the program
     * (a non-PIE executable below 0x10000000): llvm-symbolizer --obj=simrun names them */
    {
        const ucontext_t *uc = (const ucontext_t *)ctx;
        const uint64_t pc = (uint64_t)uc->uc_mcontext.gregs[16] /* REG_RIP */;
        const uint64_t *sp = (const uint64_t *)uc->uc_mcontext.gregs[15] /* REG_RSP */;
        PUT("; pc ");
        if (pc >> 32)
            PUT(sim_hex32(h, (uint32_t)(pc >> 32)));
        PUT(sim_hex32(h, (uint32_t)pc) + (pc >> 32 ? 2 : 0));
        {   /* a pc outside the program (a shared library's: libc's string functions under a guest pointer) and the
             * library return addresses on the stack, named by the loader (dladdr: not signal-safe, the process ends) */
            sim_dl_info di;
            if (pc >> 32 && dladdr((void *)(uintptr_t)pc, &di) && di.dli_fname) {
                PUT(" (");
                PUT(di.dli_sname ? di.dli_sname : di.dli_fname);
                PUT(" +");
                PUT(sim_hex32(h, (uint32_t)(pc - (uint64_t)(uintptr_t)di.dli_fbase)));
                PUT(")");
            }
            for (int i = 0, k = 0; i < 64 && k < 4; i++)
                if (sp[i] >> 32 && dladdr((void *)(uintptr_t)sp[i], &di) && di.dli_fname) {
                    PUT(k++ ? ", " : "; library words ");
                    PUT(di.dli_sname ? di.dli_sname : "+");
                    PUT(sim_hex32(h, (uint32_t)(sp[i] - (uint64_t)(uintptr_t)di.dli_fbase)));
                }
        }
        {   /* the line so far said first: the stack walk below may read past a thread's stack (crash4) */
            line[n] = 0;
            sim_os_say(line);
        }
        s_chain_n = 0;
        _Unwind_Backtrace(chain_step, 0);
        if (s_chain_n) {
            PUT("; calls");
            for (int i = 0; i < s_chain_n; i++) {
                PUT(" ");
                if (s_chain[i] >> 32) {
                    sim_dl_info di;
                    PUT(dladdr((void *)(uintptr_t)s_chain[i], &di) && di.dli_fname ? "lib+" : "?");
                    PUT(sim_hex32(h, (uint32_t)(s_chain[i] - (uint64_t)(uintptr_t)di.dli_fbase)));
                } else
                    PUT(sim_hex32(h, (uint32_t)s_chain[i]));
            }
        }
        PUT("; stack");
        const uint8_t *top = (const uint8_t *)sp >= sbias && (uint64_t)((const uint8_t *)sp - sbias) < s_window
                                 ? sbias + 0x90100000u : (const uint8_t *)(sp + 2048);  /* the sim's stack ends there */
        for (int i = 0, k = 0; (const uint8_t *)(sp + i + 1) <= top && i < 4096 && k < 16; i++)
            if (sp[i] >= 0x200000u && sp[i] < 0x10000000u) {
                PUT(" ");
                PUT(sim_hex32(h, (uint32_t)sp[i]));
                k++;
            }
    }
#endif
#undef PUT
    line[n] = 0;
    sim_os_say(line);
    if (sim_os_crash_hook)
        sim_os_crash_hook(0);
    write_profile();
    _exit(70);
}

void sim_os_fault_reporter(const uint8_t *bias, uint64_t window, const char *const *names, uint32_t count,
                           uint64_t stub_base)
{
    s_bias = bias;
    s_window = window;
    s_names = names;
    s_count = count;
    s_stub_base = stub_base;
    static uint8_t alt[64 * 1024];
    stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt, .ss_flags = 0};
    sigaltstack(&ss, 0);
    struct sigaction sa;
    sa.sa_sigaction = on_fault;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
    sigaction(SIGFPE, &sa, 0);
}
#else
void sim_os_fault_reporter(const uint8_t *bias, uint64_t window, const char *const *names, uint32_t count,
                           uint64_t stub_base)
{
    (void)bias, (void)window, (void)names, (void)count, (void)stub_base;
}
#endif

void sim_os_stack_bounds(struct sim_ctx *from, struct sim_ctx *to) { (void)from, (void)to; }
