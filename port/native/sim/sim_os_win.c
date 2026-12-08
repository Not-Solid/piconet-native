/* sim_os_win.c: sim_os.h on Windows (x86-64): the arena's window over VirtualAlloc, files over CreateFile, the fault
 * reporter as a vectored exception handler, and the sim's stack made the thread's stack while the sim runs on it
 * (the TEB's stack bounds: Windows' unwinder, its stack walks and C++ exceptions thrown inside a DLL the sim calls,
 * such as Aurora, check every frame against them).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>
#include "sim_os.h"
#include "sim_arena.h"

#define WIN32_LEAN_AND_MEAN 1
#include <windows.h>
#include <stdlib.h>

void *sim_os_reserve(uint64_t size)
{
    /* twice the size reserved to find an aligned place, given back, then the aligned part reserved alone (another
     * thread may take the place in between: tried again) */
    for (int attempt = 0; attempt < 16; attempt++) {
        uint8_t *p = (uint8_t *)VirtualAlloc(0, (SIZE_T)(2 * size), MEM_RESERVE, PAGE_NOACCESS);
        if (!p)
            return 0;
        uint8_t *q = (uint8_t *)(((uintptr_t)p + (size - 1)) & ~(uintptr_t)(size - 1));
        VirtualFree(p, 0, MEM_RELEASE);
        void *r = VirtualAlloc(q, (SIZE_T)size, MEM_RESERVE, PAGE_NOACCESS);
        if (r == q)
            return q;
        if (r)
            VirtualFree(r, 0, MEM_RELEASE);
    }
    return 0;
}

/* the shared part: one pagefile-backed section, viewed at the part of each window. A window is reserved as two ranges
 * around the part, the view between them (VirtualAlloc cannot reserve over a view): the 4 GiB place is found as
 * sim_os_reserve finds it, given back, then the three taken at once; another thread may take a piece in between:
 * tried again */
static HANDLE s_section;
static uint64_t s_section_len;
void *sim_os_reserve_shared(uint64_t size, uint64_t at, uint64_t len)
{
    if (!s_section) {
        s_section = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, (DWORD)(len >> 32), (DWORD)len, NULL);
        if (!s_section)
            return 0;
        s_section_len = len;
    }
    if (len != s_section_len)
        return 0;
    for (int attempt = 0; attempt < 16; attempt++) {
        uint8_t *p = (uint8_t *)VirtualAlloc(0, (SIZE_T)(2 * size), MEM_RESERVE, PAGE_NOACCESS);
        if (!p)
            return 0;
        uint8_t *q = (uint8_t *)(((uintptr_t)p + (size - 1)) & ~(uintptr_t)(size - 1));
        VirtualFree(p, 0, MEM_RELEASE);
        void *lo = VirtualAlloc(q, (SIZE_T)at, MEM_RESERVE, PAGE_NOACCESS);
        void *v = lo == q ? MapViewOfFileEx(s_section, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)len, q + at) : 0;
        void *hi = v == q + at ? VirtualAlloc(q + at + len, (SIZE_T)(size - at - len), MEM_RESERVE, PAGE_NOACCESS) : 0;
        if (hi == q + at + len)
            return q;
        if (hi)
            VirtualFree(hi, 0, MEM_RELEASE);
        if (v)
            UnmapViewOfFile(v);
        if (lo)
            VirtualFree(lo, 0, MEM_RELEASE);
    }
    return 0;
}

void sim_os_release_shared(void *p, uint64_t size, uint64_t at, uint64_t len)
{
    (void)size;
    uint8_t *q = (uint8_t *)p;
    VirtualFree(q + at + len, 0, MEM_RELEASE);
    UnmapViewOfFile(q + at);
    VirtualFree(q, 0, MEM_RELEASE);
}

int sim_os_commit(void *p, uint64_t size)
{
    /* zeroed, and zeroed again on a second commit of the same part (as a fresh anonymous mapping is on Linux):
     * decommitted first, which also drops a read-only protection */
    VirtualFree(p, (SIZE_T)size, MEM_DECOMMIT);
    return VirtualAlloc(p, (SIZE_T)size, MEM_COMMIT, PAGE_READWRITE) == p ? 0 : -1;
}

void sim_os_release(void *p, uint64_t size)
{
    (void)size;
    VirtualFree(p, 0, MEM_RELEASE);
}

void *sim_os_pages(uint64_t size) { return VirtualAlloc(0, (SIZE_T)size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }

void sim_os_pages_free(void *p, uint64_t size)
{
    (void)size;
    if (p)
        VirtualFree(p, 0, MEM_RELEASE);
}

sim_os_kd sim_os_kd_counts;

/* (the call and its time counted: sim_os.h sim_os_kd) */
static int protect_counted(void *p, uint64_t size, DWORD how)
{
    DWORD old;
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    const int r = VirtualProtect(p, (SIZE_T)size, how, &old) ? 0 : -1;
    QueryPerformanceCounter(&t1);
    __atomic_fetch_add(&sim_os_kd_counts.protects, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&sim_os_kd_counts.protect_ticks, (uint64_t)(t1.QuadPart - t0.QuadPart), __ATOMIC_RELAXED);
    return r;
}

int sim_os_read_only(void *p, uint64_t size) { return protect_counted(p, size, PAGE_READONLY); }

int sim_os_read_write(void *p, uint64_t size) { return protect_counted(p, size, PAGE_READWRITE); }

int sim_os_no_access(void *p, uint64_t size) { return protect_counted(p, size, PAGE_NOACCESS); }

int64_t sim_os_read_file(const char *path, void *buf, uint64_t size)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    LARGE_INTEGER end;
    if (!GetFileSizeEx(h, &end) || (uint64_t)end.QuadPart != size) {
        CloseHandle(h);
        return end.QuadPart < 0 ? -1 : (int64_t)end.QuadPart;
    }
    uint64_t got = 0;
    while (got < size) {
        DWORD n = 0, want = (DWORD)(size - got > 0x40000000u ? 0x40000000u : size - got);
        if (!ReadFile(h, (uint8_t *)buf + got, want, &n, 0) || n == 0)
            break;
        got += n;
    }
    CloseHandle(h);
    return got == size ? (int64_t)size : -1;
}

void sim_os_say(const char *line)
{
    size_t n = 0;
    while (line[n])
        n++;
    HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
    DWORD w;
    WriteFile(e, line, (DWORD)n, &w, 0);
    WriteFile(e, "\n", 1, &w, 0);
}

extern int __llvm_profile_write_file(void) __attribute__((weak));
static void write_profile(void)
{
    if (__llvm_profile_write_file)
        (void)__llvm_profile_write_file();
}

/* The end of a fault or a stop: TerminateProcess, never ExitProcess. ExitProcess kills the other threads where they
 * stand and then runs every DLL's detach and the C runtime's exit, which wait for what those threads held (the
 * loader's, the heap's, Dawn's locks): after a fault on one of several busy threads it blocked until the run's cap
 * (native/crash-path, 2026-11-19). The log's lines are already written (sim_os_say: the system's own write). */
void sim_os_exit(int status)
{
    write_profile();
    TerminateProcess(GetCurrentProcess(), (UINT)status);
    ExitProcess((UINT)status);   /* (never reached) */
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

/* ---- the fault reporter ----
 * A vectored handler sees every exception of the process first, the ones Aurora, Dawn and the GPU driver raise and
 * handle themselves included. It reports only a fault of this program's own code (the faulting instruction inside
 * the executable's image) or an access inside the arena's window or the data stubs; anything else goes on to its
 * owner's handlers. sim_os_fault_hook (optional) runs once before the report (the program's --dump). */
static const uint8_t *s_bias;
static uint64_t s_window, s_stub_base;
static const char *const *s_names;
static uint32_t s_count;
static uintptr_t s_image_lo, s_image_hi;
void (SIM_PROGCALL *sim_os_fault_hook)(void);
void (SIM_PROGCALL *sim_os_trap_hook)(uint64_t pc);   /* an integer division trap of the program's code (app_main.c: on_fpe) */
void (SIM_PROGCALL *sim_os_crash_hook)(void *exception);   /* sim_os.h: the program's (app_crash.c), last */

static void image_bounds(void)
{
    if (s_image_hi)
        return;
    const uint8_t *base = (const uint8_t *)GetModuleHandleA(0);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    s_image_lo = (uintptr_t)base;
    s_image_hi = (uintptr_t)base + nt->OptionalHeader.SizeOfImage;
}

/* ours: 0 not the program's (reported only when it touches the arena or a stub), 1 the program's code, 2 an exception
 * nobody handled (any code), 3 another module's code running on the sim's stack */
static LONG report(EXCEPTION_POINTERS *ep, int ours);

/* SIM_WATCH=GUESTADDR (a debugging aid): every write to that word, with the pc and the stack words in the program's
 * image, by the CPU's debug register 0 (set from inside the handler: a thread's own context takes them there);
 * SIM_WATCH_MAX lines (default 200), then the watch is off */
#define WATCH_ARM 0xE0574154u
static uint64_t s_watch;
static long s_watch_left;
static LONG watch(EXCEPTION_POINTERS *ep)
{
    CONTEXT *c = ep->ContextRecord;
    if (ep->ExceptionRecord->ExceptionCode == WATCH_ARM) {
        c->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        c->Dr0 = s_watch;
        c->Dr7 = (c->Dr7 & ~0xF0003ull) | 1ull | (1ull << 16) | (3ull << 18);   /* L0, a write, 4 bytes */
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (!(c->Dr6 & 1))
        return EXCEPTION_CONTINUE_SEARCH;
    c->Dr6 = 0;
    char line[512], h[24];
    const uint8_t *at = (const uint8_t *)(uintptr_t)s_watch;
    uint32_t v = (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3];
    int n = 0;
    const char *head = "sim: watch: write, now ";
    for (const char *q = head; *q; q++) line[n++] = *q;
    sim_hex32(h, v);
    for (const char *q = h; *q; q++) line[n++] = *q;
    for (const char *q = "; pc"; *q; q++) line[n++] = *q;
    const uint64_t *sp = (const uint64_t *)c->Rsp;
    uint64_t words[1 + 24];
    int k = 0;
    words[k++] = c->Rip;
    const uint64_t *top = (const uint64_t *)((NT_TIB *)NtCurrentTeb())->StackBase;
    for (int i = 0; i < 400 && k < 25 && sp + i < top; i++)
        if (sp[i] >= s_image_lo && sp[i] < s_image_hi)
            words[k++] = sp[i];
    for (int i = 0; i < k && n < (int)sizeof line - 24; i++) {
        line[n++] = ' ';
        sim_hex32(h, (uint32_t)words[i]);
        for (const char *q = h; *q; q++) line[n++] = *q;
    }
    line[n] = 0;
    sim_os_say(line);
    if (--s_watch_left <= 0) {
        c->ContextFlags |= CONTEXT_DEBUG_REGISTERS;
        c->Dr7 &= ~1ull;
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

static LONG on_exception_asked(EXCEPTION_POINTERS *ep);
/* (every exception that reaches this handler counted, with its time: sim_os.h sim_os_kd) */
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *ep)
{
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    const LONG r = on_exception_asked(ep);
    QueryPerformanceCounter(&t1);
    __atomic_fetch_add(&sim_os_kd_counts.calls, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&sim_os_kd_counts.ticks, (uint64_t)(t1.QuadPart - t0.QuadPart), __ATOMIC_RELAXED);
    return r;
}
static LONG on_exception_asked(EXCEPTION_POINTERS *ep)
{
    if (s_watch && (ep->ExceptionRecord->ExceptionCode == WATCH_ARM ||
                    ep->ExceptionRecord->ExceptionCode == EXCEPTION_SINGLE_STEP)) {
        const LONG r = watch(ep);
        if (r != EXCEPTION_CONTINUE_SEARCH)
            return r;
    }
    const uint64_t pc = ep->ContextRecord->Rip;
    /* the program's own code, or anything running on the sim's stack (a C library call the game's code made: the
     * search for a frame handler would stop at the stack switch, where the thread's stack bounds end, and the
     * process would end with no report) */
    const uint8_t *sp = (const uint8_t *)ep->ContextRecord->Rsp;
    const int on_sim_stack = ppc_mem_bias && sp >= ppc_mem_bias + SIM_ARENA_STACK &&
                             sp < ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE;
    const int in_image = pc >= s_image_lo && pc < s_image_hi;
    return report(ep, in_image ? 1 : on_sim_stack ? 3 : 0);
}

/* the last chance: an exception nobody handled (a fault inside the C library or a DLL), reported the same way, with
 * the module the faulting instruction is in */
static LONG WINAPI on_unhandled(EXCEPTION_POINTERS *ep) { return report(ep, 2); }

static LONG report(EXCEPTION_POINTERS *ep, int ours)
{
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    const uint64_t pc = ep->ContextRecord->Rip;
    if (code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_INT_OVERFLOW) {
        if (!ours)
            return EXCEPTION_CONTINUE_SEARCH;
        if (sim_os_trap_hook)
            sim_os_trap_hook(pc);
        sim_os_say("sim: an integer division trap (by zero, or the lowest value by -1)");
        if (sim_os_crash_hook)
            sim_os_crash_hook(ep);
        sim_os_exit(73);
    }
    if (ours != 2 && code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_IN_PAGE_ERROR &&
        code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION)
        return EXCEPTION_CONTINUE_SEARCH;
    const uint8_t *at = ep->ExceptionRecord->NumberParameters >= 2
                            ? (const uint8_t *)ep->ExceptionRecord->ExceptionInformation[1] : (const uint8_t *)pc;
    /* the arena running now (ppc_mem_bias: a course switch's cut makes another arena the shown one and frees the old,
     * whose window s_bias may still name), else the one the reporter was set up with */
    const uint8_t *bias = ppc_mem_bias && at >= ppc_mem_bias && (uint64_t)(at - ppc_mem_bias) < s_window ? ppc_mem_bias : s_bias;
    const int in_window = bias && at >= bias && (uint64_t)(at - bias) < s_window;
    const int in_stubs = s_count && (uint64_t)(uintptr_t)at >= s_stub_base &&
                         (uint64_t)(uintptr_t)at < s_stub_base + (uint64_t)s_count * 0x100u;
    if (!ours && !in_window && !in_stubs)
        return EXCEPTION_CONTINUE_SEARCH;
    if (ours == 2 && code == 0x406D1388u)   /* a thread name for a debugger: nothing to report */
        return EXCEPTION_CONTINUE_SEARCH;
    /* One report. A fault inside the report itself (the same thread) or a second thread's fault while it is written
     * is said in one short line, never a silent exit: the owner's crash of 2026-11-16 (crash4) ended with exit 70 and
     * no line, the report's stack walk having read past its thread's stack and faulted again */
    static volatile LONG once, s_thread;
    static volatile uint64_t s_first_pc;
    char h[11], line[900];
    size_t n = 0;
#define PUT(s) for (const char *p_ = (s); *p_ && n < sizeof line - 1; ) line[n++] = *p_++
#define PUT64(v) do { const uint64_t v_ = (v); if (v_ >> 32) { PUT(sim_hex32(h, (uint32_t)(v_ >> 32))); \
                      PUT(sim_hex32(h, (uint32_t)v_) + 2); } else PUT(sim_hex32(h, (uint32_t)v_)); } while (0)
    if (InterlockedExchange(&once, 1)) {
        const int nested = (DWORD)s_thread == GetCurrentThreadId();
        if (!nested)
            Sleep(45000);   /* (the first report is being written by its own thread: it ends the process, its dump
                             * given at most 25 s, app_crash.c; this wait only bounds a first report that never ends) */
        PUT(nested ? "sim: a fault while the fault before it was reported (that one's pc " : "sim: a second fault, on another thread, while a fault was reported (its pc ");
        PUT64(s_first_pc);
        PUT("): exception ");
        PUT(sim_hex32(h, (uint32_t)code));
        PUT(" at pc ");
        PUT64(pc);
        PUT(", address ");
        PUT64((uint64_t)(uintptr_t)at);
        line[n] = 0;
        sim_os_say(line);
        sim_os_exit(70);
    }
    s_thread = (LONG)GetCurrentThreadId(), s_first_pc = pc;
    {   /* the essentials first, in case anything after them faults */
        PUT("sim: fault: exception ");
        PUT(sim_hex32(h, (uint32_t)code));
        PUT(" at pc ");
        PUT64(pc);
        PUT(", address ");
        PUT64((uint64_t)(uintptr_t)at);
        PUT(ours == 1 ? " (the program's code)" : ours == 2 ? " (nobody handled it)" : ours == 3 ? " (on the sim's stack)" : " (another module)");
        line[n] = 0;
        sim_os_say(line);
        n = 0;
    }
    if (sim_os_fault_hook)
        sim_os_fault_hook();
    PUT(code == EXCEPTION_STACK_OVERFLOW ? "sim: stack overflow" : code == EXCEPTION_ILLEGAL_INSTRUCTION ||
        code == EXCEPTION_PRIV_INSTRUCTION ? "sim: illegal instruction" : "sim: memory fault");
    if (ep->ExceptionRecord->NumberParameters >= 2)
        PUT(ep->ExceptionRecord->ExceptionInformation[0] == 1 ? " (a write)" :
            ep->ExceptionRecord->ExceptionInformation[0] == 8 ? " (an execution)" : " (a read)");
    if (in_window) {
        PUT(" at guest address ");
        PUT(sim_hex32(h, (uint32_t)(at - bias)));
        if (bias != ppc_mem_bias)
            PUT(" of an arena not running now (a race freed at a cut?)");
        PUT(" (not a committed part of the arena: sim_arena.h)");
    } else if (in_stubs) {
        PUT(" in the data stub of ");
        PUT(s_names[((uint64_t)(uintptr_t)at - s_stub_base) / 0x100u]);
        PUT(": a global the generated tree has not placed in the arena yet (README, the memory rule, item 6)");
    } else {
        PUT(" at host address ");
        PUT(sim_hex32(h, (uint32_t)((uint64_t)(uintptr_t)at >> 32)));
        PUT(sim_hex32(h, (uint32_t)(uintptr_t)at) + 2);
    }
    /* where: the faulting instruction and the words on the stack that look like return addresses into the program
     * (linked at a fixed low base, build-win.sh: llvm-symbolizer --obj=piconet-native.exe names them, with the PDB) */
    PUT("; pc ");
    if (pc >> 32) {
        PUT(sim_hex32(h, (uint32_t)(pc >> 32)));
        PUT(sim_hex32(h, (uint32_t)pc) + 2);
    } else {
        PUT(sim_hex32(h, (uint32_t)pc));
    }
    if (ours >= 2) {
        HMODULE mod = 0;
        char file[MAX_PATH];
        PUT(" (exception ");
        PUT(sim_hex32(h, (uint32_t)code));
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)(uintptr_t)pc, &mod) && GetModuleFileNameA(mod, file, sizeof file)) {
            PUT(" in ");
            PUT(file);
            PUT(" +");
            PUT(sim_hex32(h, (uint32_t)(pc - (uintptr_t)mod)));
        }
        PUT(")");
    }
    PUT("; stack");
    /* the words up to the thread's own stack top (the TEB's StackBase: the sim's stack while the sim runs on it,
     * sim_call_on_stack), never past it: a thread near its top (a worker's small stack) faulted again here */
    const uint64_t *sp = (const uint64_t *)ep->ContextRecord->Rsp;
    const NT_TIB *tib = (const NT_TIB *)NtCurrentTeb();
    const uint8_t *top = (const uint8_t *)tib->StackBase;
    if (ppc_mem_bias && (const uint8_t *)sp >= ppc_mem_bias + SIM_ARENA_STACK &&
        (const uint8_t *)sp < ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE)
        top = ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE;
    else if ((const uint8_t *)sp < (const uint8_t *)tib->StackLimit || (const uint8_t *)sp >= top)
        top = (const uint8_t *)sp;   /* (sp on no stack known: not walked) */
    for (int i = 0, k = 0; (const uint8_t *)(sp + i + 1) <= top && i < 4096 && k < 16; i++)
        if (sp[i] >= s_image_lo && sp[i] < s_image_hi) {
            PUT(" ");
            PUT(sim_hex32(h, (uint32_t)sp[i]));
            k++;
        }
#undef PUT
#undef PUT64
    line[n] = 0;
    sim_os_say(line);
    if (sim_os_crash_hook)
        sim_os_crash_hook(ep);
    sim_os_exit(70);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void install_handlers(void)
{
    static int added;
    if (added++)
        return;
    AddVectoredExceptionHandler(1, on_exception);
    SetUnhandledExceptionFilter(on_unhandled);
    /* the reports need stack room when the fault is a stack overflow */
    ULONG guarantee = 64 * 1024;
    SetThreadStackGuarantee(&guarantee);
}

void sim_os_fault_reporter(const uint8_t *bias, uint64_t window, const char *const *names, uint32_t count,
                           uint64_t stub_base)
{
    s_bias = bias;
    s_window = window;
    s_names = names;
    s_count = count;
    s_stub_base = stub_base;
    image_bounds();
    /* the stubs' addresses kept unmapped: reserved, never committed (if something holds them already, the stubs'
     * reads would not fault: said, the run goes on) */
    if (count && !VirtualAlloc((void *)(uintptr_t)stub_base, (SIZE_T)count * 0x100u, MEM_RESERVE, PAGE_NOACCESS))
        sim_os_say("sim: the data stubs' addresses could not be reserved: a read of a stub may not fault");
    install_handlers();
    const char *w = getenv("SIM_WATCH");
    if (w && bias && !s_watch) {
        const char *m = getenv("SIM_WATCH_MAX");
        s_watch_left = m ? atol(m) : 200;
        s_watch = (uint64_t)(uintptr_t)(bias + (strtoul(w, NULL, 16) & 0xFFFFFFFCu));
        RaiseException(WATCH_ARM, 0, 0, NULL);
        CONTEXT now = {.ContextFlags = CONTEXT_DEBUG_REGISTERS};
        GetThreadContext(GetCurrentThread(), &now);
        sim_os_say(now.Dr7 & 1 ? "sim: watch armed" : "sim: watch NOT armed (the debug registers did not take)");
    }
}

/* A trap handler for the program before the arena exists (app_main.c's SIGFPE equivalent): the same handler. */
void sim_os_traps(void)
{
    image_bounds();
    install_handlers();
}

/* sim_call_on_stack: the stack switch itself is sim_arena.c's (sim_call_on_stack_raw); here the thread's stack
 * bounds (the TEB's NT_TIB StackBase and StackLimit) are the sim's stack's while fn runs, then the host's again. */
void sim_call_on_stack_raw(void *stack_top, void (*fn)(void *), void *arg);
void sim_call_on_stack(void *stack_top, void (*fn)(void *), void *arg)
{
    NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
    void *base = tib->StackBase, *limit = tib->StackLimit;
    uint8_t *lo = ppc_mem_bias + SIM_ARENA_STACK, *hi = lo + SIM_ARENA_STACK_SIZE;
    if (!((uint8_t *)stack_top > lo && (uint8_t *)stack_top <= hi))
        lo = (uint8_t *)stack_top - SIM_ARENA_STACK_SIZE + 64, hi = (uint8_t *)stack_top + 64;
    tib->StackBase = hi;
    tib->StackLimit = lo;
    sim_call_on_stack_raw(stack_top, fn, arg);
    tib->StackBase = base;
    tib->StackLimit = limit;
}

/* sim_ctx_switch (sim_inst.h): the stopping side's bounds as the TEB has them now, then the other's */
#include "sim_inst.h"
void sim_os_stack_bounds(struct sim_ctx *from, struct sim_ctx *to)
{
    NT_TIB *tib = (NT_TIB *)NtCurrentTeb();
    from->stack_lo = tib->StackLimit, from->stack_hi = tib->StackBase;
    tib->StackLimit = to->stack_lo, tib->StackBase = to->stack_hi;
}

/* the k-th section of the program's own image whose name begins with `prefix` (sim_arena.c's race state), or NULL */
uint8_t *sim_os_image_section(const char *prefix, int k, size_t *size)
{
    static struct { uint8_t *at; size_t n; } found[8];
    static int count = -1;
    if (count < 0) {
        count = 0;
        uint8_t *base = (uint8_t *)GetModuleHandleA(NULL);
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
        const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
        const size_t plen = strlen(prefix);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections && count < 8; i++)
            if (strncmp((const char *)sec[i].Name, prefix, plen) == 0)
                found[count].at = base + sec[i].VirtualAddress, found[count].n = sec[i].Misc.VirtualSize, count++;
    }
    if (k < 0 || k >= count) {
        *size = 0;
        return 0;
    }
    *size = found[k].n;
    return found[k].at;
}
