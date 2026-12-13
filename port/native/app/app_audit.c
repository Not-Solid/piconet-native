/* app_audit.c: the re-run audit (tests, Linux): which of the program's own data a step run again reaches. The rollback
 * worker runs a deep rollback's steps on a thread of its own over a memory of its own (port/core rollback_worker.h);
 * whatever of the program's data (not the arena's) such a step reads or writes is shared with the game's thread, so
 * each such place must be the worker's own, or never reached on it (OffLimits). This finds them: around each step a
 * frame runs again before its last (app_step.c extra_steps_run, the steps the worker runs: endtest_extra, the delayed-
 * free pass, the machine table's sync, finwatch, the step; not the network hook), the program's writable segment is
 * made inaccessible; each first access of a page there faults, is noted (the code's place, the data's address, the
 * thread) and the page opened for the rest of that step. APP_RERUN_AUDIT=FILE writes the places at exit, one a line:
 * count, pc, data address, thread (the game's 0, another 1), a write (1) or a read (0); tools: addr2line -f for the pc,
 * nm for the data. APP_RERUN_AUDIT_EVERY=1: every access, not each page's first in a step (the page closed again
 * after the instruction, by the trap flag). The PLT's GOT stays open (every call into a shared library reads it).
 * The worker's own step loop is audited the same way where a job runs on the game's thread (the worker's "compare"
 * and "check": app_step.c app_step_worker, opened around its hook and its mode point, app_worker.cpp).
 * tools/stepaudit.py names the places and judges them: a step may write nothing there and read only what
 * port/native/sim/step-host-data.tsv calls frozen (sim_inst.h) or step-audit.tsv lists.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#if defined(__linux__) && defined(__x86_64__)   /* (the trap flag: x86-64 only; elsewhere the stubs below, L-ARM.5) */
#define _GNU_SOURCE
#include <link.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#include "app_launch.h"   /* app_at_end */

extern __thread int sim_on_worker;   /* sim_arena.h: this thread runs a worker's job (thread-local: outside the segment) */

#define MOST 4096
typedef struct {
    uintptr_t pc, data;
    uint64_t count;
    int other, write;
} audit_place;
/* everything the handler reads or writes lives in this mapping, outside the protected segment */
typedef struct {
    uintptr_t lo, hi;
    uintptr_t hole_lo, hole_hi;   /* the PLT's GOT, left open: every call into a shared library reads it */
    uintptr_t hole[8][2];         /* the ranges left open, in order (the GOT's, APP_RERUN_AUDIT_OPEN's) */
    int holes;
    int active, every, worker;
    long home;
    struct sigaction before;
    uint32_t n;
    uint64_t steps, faults, foreign, depth, most, skip, skipped;
    audit_place places[MOST];
    char path[1024];
} audit_state;
/* at a fixed address, so that the handler finds it on any thread without reading the protected segment */
#define AUDIT_AT ((audit_state *)(uintptr_t)0x6F0000000000ull)
static __thread int t_open;   /* this thread closed the segment (thread-local: outside it) */
static __thread uintptr_t t_pages[8];   /* APP_RERUN_AUDIT_EVERY: the pages one instruction opened */
static __thread int t_opened;

/* after the instruction that opened them: the pages closed again while the segment is (on_fault's trap flag) */
static void on_step(int sig, siginfo_t *info, void *context)
{
    (void)sig, (void)info;
    audit_state *a = AUDIT_AT;
    for (int i = 0; i < t_opened; i++)
        if (a->active)
            mprotect((void *)t_pages[i], 0x1000, PROT_NONE);
    t_opened = 0;
    ((ucontext_t *)context)->uc_mcontext.gregs[REG_EFL] &= ~0x100;
}

static int find_segment(struct dl_phdr_info *info, size_t size, void *arg)
{
    (void)size;
    audit_state *a = arg;
    if (info->dlpi_name && info->dlpi_name[0])
        return 0;   /* the executable is the first, nameless one */
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        if (p->p_type == PT_DYNAMIC) {
            uintptr_t got = 0, rel = 0;
            for (const ElfW(Dyn) *d = (const ElfW(Dyn) *)(info->dlpi_addr + p->p_vaddr); d->d_tag != DT_NULL; d++) {
                if (d->d_tag == DT_PLTGOT)
                    got = d->d_un.d_ptr;
                else if (d->d_tag == DT_PLTRELSZ)
                    rel = d->d_un.d_val;
            }
            if (got) {
                a->hole_lo = got & ~(uintptr_t)0xFFF;
                a->hole_hi = (got + (rel / sizeof(ElfW(Rela)) + 3) * sizeof(void *) + 0xFFF) & ~(uintptr_t)0xFFF;
            }
        }
        if (p->p_type == PT_GNU_RELRO)
            continue;
        if (p->p_type == PT_LOAD && (p->p_flags & PF_W)) {
            const uintptr_t lo = (info->dlpi_addr + p->p_vaddr) & ~(uintptr_t)0xFFF;
            const uintptr_t hi = (info->dlpi_addr + p->p_vaddr + p->p_memsz + 0xFFF) & ~(uintptr_t)0xFFF;
            if (hi > a->hi)
                a->lo = lo, a->hi = hi;   /* (the last one: the first is RELRO, read-only once the program runs) */
        }
    }
    return 1;
}

/* the segment but its holes (the PLT's GOT; APP_RERUN_AUDIT_OPEN's ranges), to `prot` */
static void protect(const audit_state *a, int prot)
{
    uintptr_t at = a->lo;
    for (int i = 0; i <= a->holes; i++) {
        const uintptr_t to = i < a->holes ? a->hole[i][0] : a->hi;
        if (to > at)
            mprotect((void *)at, to - at, prot);
        if (i < a->holes && a->hole[i][1] > at)
            at = a->hole[i][1];
    }
}

static void add_hole(audit_state *a, uintptr_t lo, uintptr_t hi)
{
    lo &= ~(uintptr_t)0xFFF, hi = (hi + 0xFFF) & ~(uintptr_t)0xFFF;
    if (hi <= lo || a->holes >= 8)
        return;
    int k = a->holes++;
    while (k > 0 && a->hole[k - 1][0] > lo) {   /* (kept in order) */
        a->hole[k][0] = a->hole[k - 1][0], a->hole[k][1] = a->hole[k - 1][1];
        k--;
    }
    a->hole[k][0] = lo, a->hole[k][1] = hi;
}

static void on_fault(int sig, siginfo_t *info, void *context)
{
    audit_state *a = __atomic_load_n(&AUDIT_AT->hi, __ATOMIC_ACQUIRE) ? AUDIT_AT : NULL;
    const uintptr_t at = (uintptr_t)info->si_addr;
    if (a && a->active && info->si_code == SEGV_ACCERR && at >= a->lo && at < a->hi) {
        const uintptr_t pc = (uintptr_t)((ucontext_t *)context)->uc_mcontext.gregs[REG_RIP];
        const int other = syscall(SYS_gettid) != a->home;
        const int write = (((ucontext_t *)context)->uc_mcontext.gregs[REG_ERR] & 2) != 0;
        uint32_t k = 0;
        while (k < a->n && !(a->places[k].pc == pc && a->places[k].other == other && a->places[k].write == write))
            k++;
        if (k == a->n && a->n < MOST)
            a->places[a->n++] = (audit_place){pc, at, 0, other, write};
        if (k < MOST)
            a->places[k].count++;
        a->faults++;
        const uintptr_t page = at & ~(uintptr_t)0xFFF;
        mprotect((void *)page, 0x1000, PROT_READ | PROT_WRITE);
        if (a->every && t_opened < 8) {
            /* every access: the page closed again after this one instruction (the trap flag: on_step) */
            t_pages[t_opened++] = page;
            ((ucontext_t *)context)->uc_mcontext.gregs[REG_EFL] |= 0x100;
        }
        return;
    }
    if (a && a->active) {
        /* a fault the audit does not own while the segment is closed (the undo log's guard, the locked cache's record):
         * the segment opened for the rest of this step, the handler that was in front before ours put back, and the
         * instruction faults again under it on return (app_audit_begin puts ours in front again) */
        a->foreign++;
        a->active = 0;
        protect(a, PROT_READ | PROT_WRITE);
        sigaction(SIGSEGV, &a->before, NULL);
        return;
    }
    if (a && ++a->depth > 4) {   /* (a chain that comes back here: the fault is nobody's) */
        char line[160];
        const int n = snprintf(line, sizeof line, "app: re-run audit: a fault no handler takes: address %lx, pc %lx, code %d\n",
                               (unsigned long)at, (unsigned long)((ucontext_t *)context)->uc_mcontext.gregs[REG_RIP], info->si_code);
        if (n > 0 && write(2, line, (size_t)n) < 0) {}
        signal(sig, SIG_DFL);
        return;
    }
    if (a && (a->before.sa_flags & SA_SIGINFO) && a->before.sa_sigaction) {
        a->before.sa_sigaction(sig, info, context);
        a->depth = 0;
        return;
    }
    if (a && a->before.sa_handler != SIG_DFL && a->before.sa_handler != SIG_IGN && a->before.sa_handler)
        return a->before.sa_handler(sig);
    signal(sig, SIG_DFL);
}

static void audit_report(void)
{
    audit_state *a = AUDIT_AT;
    FILE *f = fopen(a->path, "w");
    if (!f)
        return;
    fprintf(f, "# app_audit: %llu steps, %llu faults, %llu steps opened by a fault not the audit's, segment %lx..%lx\n",
            (unsigned long long)a->steps, (unsigned long long)a->faults, (unsigned long long)a->foreign, (unsigned long)a->lo, (unsigned long)a->hi);
    for (uint32_t k = 0; k < a->n; k++)
        fprintf(f, "%llu %lx %lx %d %d\n", (unsigned long long)a->places[k].count, (unsigned long)a->places[k].pc,
                (unsigned long)a->places[k].data, a->places[k].other, a->places[k].write);
    fclose(f);
}

static int audit_on(void)
{
    static int on = -1;
    if (on >= 0)
        return on;
    const char *path = getenv("APP_RERUN_AUDIT");
    on = 0;
    if (!path || !*path)
        return 0;
    audit_state *a = mmap(AUDIT_AT, sizeof *a, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (a != AUDIT_AT)
        return 0;
    snprintf(a->path, sizeof a->path, "%s", path);
    audit_state probe;
    memset(&probe, 0, sizeof probe);
    dl_iterate_phdr(find_segment, &probe);
    if (!probe.hi)
        return 0;
    a->lo = probe.lo;
    if (probe.hole_hi)
        add_hole(a, probe.hole_lo, probe.hole_hi);
    /* APP_RERUN_AUDIT_OPEN=LO-HI[,LO-HI]: host ranges (hex) left open too (big tables only read, which the every-access
     * audit would trap at each read) */
    for (const char *o = getenv("APP_RERUN_AUDIT_OPEN"); o && *o;) {
        char *end;
        const uintptr_t lo = strtoull(o, &end, 16);
        if (*end != '-')
            break;
        const uintptr_t hi = strtoull(end + 1, &end, 16);
        add_hole(a, lo, hi);
        o = *end == ',' ? end + 1 : end;
        if (*end != ',')
            break;
    }
    a->home = syscall(SYS_gettid);
    struct sigaction mine;
    memset(&mine, 0, sizeof mine);
    mine.sa_sigaction = on_fault;
    /* SA_NODEFER: a handler chained behind this one (the undo log's guard, the locked cache's record, sim_os's
     * reporter) reads its own statics in the closed segment; that nested fault is this handler's again */
    mine.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&mine.sa_mask);
    sigaction(SIGSEGV, &mine, &a->before);
    /* APP_RERUN_AUDIT_EVERY=1: every access of the segment, not only each page's first in a step (slow) */
    a->every = getenv("APP_RERUN_AUDIT_EVERY") != NULL;
    /* APP_RERUN_AUDIT_WORKER=1: only the steps of the worker's own loop (a job on the game's thread), not the frame's
     * re-runs: those are the game thread's, whose own bookkeeping (the trace, the per-machine rollback's lanes) is not
     * a worker's; tools/stepaudit.py judges such a run */
    a->worker = getenv("APP_RERUN_AUDIT_WORKER") != NULL;
    /* APP_RERUN_AUDIT_MOST=N: only the first N steps run again are audited (the slow every-access audit on a part) */
    a->most = getenv("APP_RERUN_AUDIT_MOST") ? strtoull(getenv("APP_RERUN_AUDIT_MOST"), NULL, 0) : 0;
    /* APP_RERUN_AUDIT_SKIP=N: the first N steps that would be audited are not (a later part of the race: its end) */
    a->skip = getenv("APP_RERUN_AUDIT_SKIP") ? strtoull(getenv("APP_RERUN_AUDIT_SKIP"), NULL, 0) : 0;
    if (a->every) {
        struct sigaction step;
        memset(&step, 0, sizeof step);
        step.sa_sigaction = on_step;
        step.sa_flags = SA_SIGINFO;
        sigemptyset(&step.sa_mask);
        sigaction(SIGTRAP, &step, NULL);
    }
    __atomic_store_n(&a->hi, probe.hi, __ATOMIC_RELEASE);
    app_at_end(audit_report);
    fprintf(stderr, "app: re-run audit: the program's writable segment %lx..%lx (%lu KiB) closed around each step run "
            "again before its frame's last\n", (unsigned long)a->lo, (unsigned long)a->hi, (unsigned long)((a->hi - a->lo) >> 10));
    return on = 1;
}

void app_audit_begin(void)
{
    if (!audit_on())
        return;
    audit_state *a = AUDIT_AT;
    /* (the game's thread only: the segment is closed for every thread at once, so a worker's own thread cannot be
     * audited while the game runs beside it; its steps are audited where they run on the game's thread, the worker's
     * "compare" and "check", app_worker.cpp S1) */
    if (syscall(SYS_gettid) != a->home)
        return;
    if (a->worker && !sim_on_worker)   /* APP_RERUN_AUDIT_WORKER: the worker's own steps only */
        return;
    if (a->skipped < a->skip) {   /* APP_RERUN_AUDIT_SKIP: the steps before the audited part */
        a->skipped++;
        return;
    }
    if (a->most && a->steps >= a->most)
        return;
    a->steps++;
    /* ours in front (the undo log's guard puts itself in front at its starts): what was there is the next */
    struct sigaction now;
    if (sigaction(SIGSEGV, NULL, &now) == 0 && !((now.sa_flags & SA_SIGINFO) && now.sa_sigaction == on_fault)) {
        struct sigaction mine;
        memset(&mine, 0, sizeof mine);
        mine.sa_sigaction = on_fault;
        mine.sa_flags = SA_SIGINFO | SA_NODEFER;
        sigemptyset(&mine.sa_mask);
        sigaction(SIGSEGV, &mine, &a->before);
    }
    a->active = 1;
    t_open = 1;
    protect(a, PROT_NONE);
}

void app_audit_end(void)
{
    if (!t_open)
        return;
    t_open = 0;
    audit_state *a = AUDIT_AT;
    protect(a, PROT_READ | PROT_WRITE);
    a->active = 0;
    if (a->most && a->steps == a->most)
        audit_report();   /* (the audited part done: the places now, whatever the run does after) */
}
#else
void app_audit_begin(void) {}
void app_audit_end(void) {}
#endif
