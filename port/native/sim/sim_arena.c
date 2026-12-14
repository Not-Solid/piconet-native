/* sim_arena.c: the arena's window, its parts, the snapshot route, main.rel's sections, the sim's stack.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <string.h>
#include "sim_arena.h"
#include "sim_facts.h"
#include "sim_os.h"
#include "sim_inst.h"
#ifdef SIM_CTX_TSAN
#include <sanitizer/tsan_interface.h>
#endif

#define WINDOW_BYTES 0x100000000ull

static const struct part {
    uint32_t at, size;
    const char *what;
} PARTS[] = {
    {SIM_ARENA_RAM, SIM_ARENA_RAM_SIZE + SIM_ARENA_WINDOW_SIZE, "main memory and the data window"},
    {SIM_ARENA_LC, SIM_ARENA_LC_SIZE, "the locked cache"},
    {SIM_ARENA_STACK, SIM_ARENA_STACK_SIZE, "the sim's stack"},
    {SIM_ARENA_INST, SIM_ARENA_INST_SIZE, "the instance page (the modules' section tables)"},
    {SIM_ARENA_CARDATA, SIM_ARENA_CARDATA_SIZE, "the machine table's mapping"},
    {SIM_ARENA_HWREGS, SIM_ARENA_HWREGS_SIZE, "the hardware registers and the write-gather pipe (a sink)"},
};

_Static_assert(SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE == SIM_ARENA_WINDOW, "the data window follows main memory");
_Static_assert(SIM_WINDOW == SIM_ARENA_WINDOW && SIM_WINDOW_END == SIM_ARENA_WINDOW + SIM_ARENA_WINDOW_SIZE,
               "the facts table's data window is the arena's");
_Static_assert(SIM_LOCKED_CACHE == SIM_ARENA_LC, "the facts table's locked cache is the arena's");

static void say2(const char *a, const char *b)
{
    char line[600];
    unsigned n = 0;
    for (const char *p = a; *p && n < sizeof line - 1;)
        line[n++] = *p++;
    for (const char *p = b; p && *p && n < sizeof line - 1;)
        line[n++] = *p++;
    line[n] = 0;
    sim_os_say(line);
}

/* where a stop came from: the words on the sim's stack that look like return addresses into a non-PIE program
 * (llvm-symbolizer --obj=simrun names them) */
static __attribute__((noinline)) void say_stack(void)
{
    char h[11];
    const uint64_t *sp = (const uint64_t *)__builtin_frame_address(0);
    const uint8_t *top = ppc_mem_bias + SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE; /* the sim's stack ends there */
    for (int i = 0, k = 0; (const uint8_t *)(sp + i + 1) <= top && k < 16; i++)
        if (sp[i] >= 0x200000u && sp[i] < 0x10000000u) {
            say2("sim:   stack ", sim_hex32(h, (uint32_t)sp[i]));
            k++;
        }
}

/* a stop of the sim's own (a missing function, the memory rule) ends the program as a fault does: the program's crash
 * hook (app_crash.c: its line, the dump, the player's message) before the exit. Until 0.7.53 these two only said their
 * lines and ended, so a player saw the game close with no message and no report (fix-2: Classic's ATTACH EMBLEM) */
static void stop_as_crash(void)
{
    if (sim_os_crash_hook)
        sim_os_crash_hook(0);
}

void sim_missing(const char *what)
{
    char h[11];
    say2("sim: MISSING, stopping: ", what);
    say2("sim:   from ", sim_hex32(h, (uint32_t)(uintptr_t)__builtin_return_address(0)));
    say_stack();
    stop_as_crash();
    sim_os_exit(71);
}

void sim_mem_fault(const char *what, uint64_t value)
{
    char h[11], l[11];
    say2("sim: MEMORY RULE BROKEN, stopping: ", what);
    say2("sim:   value ", sim_hex32(h, (uint32_t)(value >> 32)));
    say2("sim:         ", sim_hex32(l, (uint32_t)value));
    say2("sim:   from ", sim_hex32(h, (uint32_t)(uintptr_t)__builtin_return_address(0)));
    say_stack();
    stop_as_crash();
    sim_os_exit(72);
}

/* the presentation part: one block shared by every window (sim_os_reserve_shared), not one per arena */
static int has_pres(uint32_t guest, uint32_t size)
{
    return guest >= SIM_ARENA_PRES && (uint64_t)guest + size <= (uint64_t)SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE;
}

int sim_arena_open(sim_arena *a)
{
    a->module = 0;
    a->bias = (uint8_t *)sim_os_reserve_shared(WINDOW_BYTES, SIM_ARENA_PRES, SIM_ARENA_PRES_SIZE);
    if (a->bias && ((uintptr_t)a->bias & (WINDOW_BYTES - 1)) != 0) {
        sim_os_say("sim: the arena's window is not at a 4 GiB boundary (sim_os_reserve)");
        sim_os_release(a->bias, WINDOW_BYTES);
        a->bias = 0;
    }
    if (!a->bias) {
        sim_os_say("sim: cannot reserve the arena's 4 GiB window with the shared presentation part");
        return -1;
    }
    for (unsigned i = 0; i < sizeof PARTS / sizeof PARTS[0]; i++)
        if (sim_os_commit(a->bias + PARTS[i].at, PARTS[i].size) != 0) {
            say2("sim: cannot commit ", PARTS[i].what);
            sim_os_release_shared(a->bias, WINDOW_BYTES, SIM_ARENA_PRES, SIM_ARENA_PRES_SIZE);
            a->bias = 0;
            return -1;
        }
    /* guest 0 plus a small offset (`(u8 *)x + 20` with x = 0, fn_1_5B30C's effect with no data): zeros,
     * as Dolphin's unmapped read; read only, so a store there still stops the program */
    if (sim_os_commit(a->bias + SIM_ARENA_LOW, SIM_ARENA_LOW_SIZE) != 0 ||
        sim_os_read_only(a->bias + SIM_ARENA_LOW, SIM_ARENA_LOW_SIZE) != 0) {
        sim_os_say("sim: cannot map the arena's low 64 KiB read only");
        sim_os_release_shared(a->bias, WINDOW_BYTES, SIM_ARENA_PRES, SIM_ARENA_PRES_SIZE);
        a->bias = 0;
        return -1;
    }
    return 0;
}

void sim_geom_arena_gone(const void *bias) __attribute__((weak));   /* sim_rules_geom.c: its model files go with it */
void sim_arena_close(sim_arena *a)
{
    if (a->bias && sim_geom_arena_gone)
        sim_geom_arena_gone(a->bias);
    if (a->bias)
        sim_os_release_shared(a->bias, WINDOW_BYTES, SIM_ARENA_PRES, SIM_ARENA_PRES_SIZE);
    if (ppc_mem_bias == a->bias)
        ppc_mem_bias = 0;
    a->bias = 0;
}

void sim_arena_use(const sim_arena *a) { ppc_mem_bias = a->bias; }

/* The running arena's instance page into another arena's (the rollback worker's, at a job's start on the game's
 * thread: its steps run the same race over a memory of their own, app/app_worker.cpp) */
void sim_arena_inst_into(uint8_t *bias)
{
    if (bias != ppc_mem_bias)
        memcpy(bias + SIM_ARENA_INST, ppc_mem_bias + SIM_ARENA_INST, SIM_ARENA_INST_SIZE);
}

__thread int sim_on_worker;

int sim_arena_has(uint32_t guest, uint32_t size)
{
    if (has_pres(guest, size))
        return 1;
    for (unsigned i = 0; i < sizeof PARTS / sizeof PARTS[0]; i++)
        if (guest >= PARTS[i].at && (uint64_t)guest + size <= (uint64_t)PARTS[i].at + PARTS[i].size)
            return 1;
    return 0;
}

static int load_part(sim_arena *a, const char *prefix, const char *ext, uint32_t at, uint32_t size)
{
    char path[1024];
    unsigned n = 0;
    for (const char *p = prefix; *p && n < sizeof path - 8;)
        path[n++] = *p++;
    for (const char *p = ext; *p;)
        path[n++] = *p++;
    path[n] = 0;
    int64_t got = sim_os_read_file(path, a->bias + at, size);
    if (got != (int64_t)size) {
        char d[21], e[21];
        say2("sim: snapshot part not loaded: ", path);
        say2("sim:   bytes expected ", sim_dec(d, size));
        say2("sim:   file size (-1: unreadable) ", got < 0 ? "-1" : sim_dec(e, (uint64_t)got));
        return -1;
    }
    return 0;
}

/* The BAT mapping of the machine table (sim_arena.h, SIM_ARENA_CARDATA): the bytes in main memory at __OSArenaHi,
 * copied to 0x23800000 and made read only */
static int map_cardata(sim_arena *a)
{
    char h[11];
    const uint32_t at = sim_r32(a, SIM_OS_ARENA_HI);
    if (at < SIM_ARENA_RAM || (uint64_t)at + SIM_ARENA_CARDATA_SIZE > (uint64_t)SIM_ARENA_RAM + SIM_ARENA_RAM_SIZE ||
        sim_r32(a, at + 40u * 0xB4u) != SIM_CARDATA_NAME0) {
        say2("sim: the machine table is not at the arena's top (__OSArenaHi): ", sim_hex32(h, at));
        return -1;
    }
    /* a fresh part (a second load into the same arena finds it read only) */
    if (sim_os_commit(a->bias + SIM_ARENA_CARDATA, SIM_ARENA_CARDATA_SIZE) != 0)
        return -1;
    const uint8_t *s = a->bias + at;
    uint8_t *d = a->bias + SIM_ARENA_CARDATA;
    for (uint32_t i = 0; i < SIM_ARENA_CARDATA_SIZE; i++)
        d[i] = s[i];
    return sim_os_read_only(d, SIM_ARENA_CARDATA_SIZE);
}

int sim_arena_load_snapshot(sim_arena *a, const char *prefix)
{
    if (load_part(a, prefix, ".ram", SIM_ARENA_RAM, SIM_ARENA_RAM_SIZE) != 0 ||
        load_part(a, prefix, ".l1", SIM_ARENA_LC, SIM_ARENA_LC_SIZE) != 0 ||
        load_part(a, prefix, ".win", SIM_ARENA_WINDOW, SIM_ARENA_WINDOW_SIZE) != 0 || map_cardata(a) != 0)
        return -1;
    return sim_arena_read_sections(a);
}

int sim_arena_read_sections(sim_arena *a)
{
    char h[11];
    const uint32_t module = sim_r32(a, SIM_MODULE_LIST);
    if (module != SIM_MAIN_REL) {
        say2("sim: the module list's first entry is not main.rel at its pinned place: ", sim_hex32(h, module));
        return -1;
    }
    const uint32_t count = sim_r32(a, module + 0x0C), table = sim_r32(a, module + 0x10);
    if (count == 0 || count > 32 || !sim_arena_has(table, count * 8)) {
        say2("sim: main.rel's section table is not where its header says: ", sim_hex32(h, table));
        return -1;
    }
    /* (into a's own instance page: a need not be the running arena) */
    uint32_t *const section = (uint32_t *)(void *)(a->bias + SIM_ARENA_INST);
    for (uint32_t k = 0; k < 32; k++)
        section[k] = k < count ? sim_r32(a, table + k * 8) & ~1u : 0;
    /* the facts table's places of .text, .rodata and .data: the header and the table must agree */
    const uint32_t want[3] = {SIM_MAIN_REL + SIM_REL_TEXT, SIM_MAIN_REL + SIM_REL_RODATA, SIM_MAIN_REL + SIM_REL_DATA};
    for (int w = 0; w < 3; w++) {
        int found = 0;
        for (uint32_t k = 0; k < count; k++)
            found |= section[k] == want[w];
        if (!found) {
            say2("sim: main.rel's header has no section at the facts table's address ", sim_hex32(h, want[w]));
            return -1;
        }
    }
    a->module = module;
    return 0;
}

/* ---- the race's host state (sim_inst.h): the sections' bounds ----
 * Two parts: the thread-local part (SIM_INST: the running thread's own copy, range 0) and the tree units' plain
 * sections (SIM_INST_UNIT, ranges 1..). */
#if defined(_WIN32)
/* the thread-local part: the running thread's copy from the first marker to the last (the linker sorts .tls$ parts by
 * name: A, then every member in M, then Z) */
__thread __attribute__((section(".tls$PINST_A"))) uint8_t sim_inst_tmark[16] = {1};
__thread __attribute__((section(".tls$PINST_Z"))) uint8_t sim_inst_tmark_end[16] = {2};
static uint8_t *tls_lo(void) { return sim_inst_tmark; }
static size_t tls_n(void) { return (size_t)(sim_inst_tmark_end + sizeof sim_inst_tmark_end - sim_inst_tmark); }
/* lld-link makes an output section ".pinst" of the data and ".pinsb" of the zeros, the zeros' sometimes in two (the
 * initialized part apart): their places are read from the program's own section table, every section named .pins* */
__attribute__((section(".pinst$m"))) uint8_t sim_inst_mark[16] = {1};
__attribute__((section(".pinsb$m"))) uint8_t sim_inst_markb[16];   /* (a zero part's own: sim_inst_check looks for it) */
uint8_t *sim_os_image_section(const char *prefix, int k, size_t *size);   /* sim_os_win.c */
static uint8_t *plain_lo(int k)
{
    size_t n;
    return sim_os_image_section(".pins", k, &n);
}
static size_t plain_n(int k)
{
    size_t n = 0;
    return sim_os_image_section(".pins", k, &n) ? n : 0;
}
#define RANGES 5
#else
/* the thread-local part: the section's image bounds moved to the running thread's block by a marker alone in a section
 * of its own (its thread address less its image address; every TLS section of the program is in one block, laid out
 * as its image) */
__thread __attribute__((section("pinsttm"))) uint8_t sim_inst_tmark[16] = {1};
extern uint8_t __start_pinstt[], __stop_pinstt[], __start_pinsttm[];
static uint8_t *tls_lo(void) { return __start_pinstt + (sim_inst_tmark - __start_pinsttm); }
static size_t tls_n(void) { return (size_t)(__stop_pinstt - __start_pinstt); }
SIM_INST uint8_t sim_inst_tmark_end[16] = {2};   /* (a member: sim_inst_check finds it inside) */
__attribute__((section("pinst"))) uint8_t sim_inst_mark[16] = {1};   /* (both sections are there in every build) */
__attribute__((section("pinstb"))) uint8_t sim_inst_markb[16];
extern uint8_t __start_pinst[], __stop_pinst[], __start_pinstb[], __stop_pinstb[];
static uint8_t *plain_lo(int k) { return k == 0 ? __start_pinst : __start_pinstb; }
static size_t plain_n(int k) { return k == 0 ? (size_t)(__stop_pinst - __start_pinst) : (size_t)(__stop_pinstb - __start_pinstb); }
#define RANGES 3
#endif
static uint8_t *range_lo(int k) { return k == 0 ? tls_lo() : plain_lo(k - 1); }
static size_t range_n(int k) { return k == 0 ? tls_n() : plain_n(k - 1); }
int sim_inst_holds(const void *p)
{
    for (int k = 0; k < RANGES; k++)
        if (range_lo(k) && (const uint8_t *)p >= range_lo(k) && (const uint8_t *)p < range_lo(k) + range_n(k))
            return 1;
    return 0;
}
/* every part where it should be: the plain ones (a zero part and a data part), the thread-local one (its two ends on
 * Windows; on Linux its last member, the marker that places it being outside it, in a section of its own: asking for
 * that marker inside failed the check there, and every Linux start ran one race at a time) */
int sim_inst_check(void)
{
#if defined(_WIN32)
    const int tls_start = sim_inst_holds(sim_inst_tmark);
#else
    const int tls_start = 1;
#endif
    return sim_inst_holds(sim_inst_markb) && sim_inst_holds(sim_inst_mark) && tls_start &&
           sim_inst_holds(sim_inst_tmark_end) && sim_inst_holds(sim_inst_tmark_end + sizeof sim_inst_tmark_end - 1);
}
uint32_t sim_inst_size(void)
{
    size_t n = 0;
    for (int k = 0; k < RANGES; k++)
        n += range_n(k);
    return (uint32_t)n;
}
void sim_inst_save(uint8_t *to)
{
    for (int k = 0; k < RANGES; k++)
        if (range_n(k))
            memcpy(to, range_lo(k), range_n(k)), to += range_n(k);
}
void sim_inst_load(const uint8_t *from)
{
    for (int k = 0; k < RANGES; k++)
        if (range_n(k))
            memcpy(range_lo(k), from, range_n(k)), from += range_n(k);
}

/* ---- the two races' contexts (sim_inst.h) ----
 * sim_ctx_switch_raw(from_sp, to_sp): the callee-saved registers of SysV's convention (the program's own functions take
 * it on Windows too: tools/winabi.py) pushed on the running stack, its pointer stored in *from_sp, then to_sp's popped
 * and returned into. A new context's stack holds six zero registers under the start (sim_ctx_start), which calls
 * r13(r12) with the stack 16-byte aligned. */
void sim_ctx_switch_raw(void **from_sp, void *to_sp);
void sim_ctx_start(void);
#if defined(__x86_64__) && !defined(_WIN32)
__asm__(".text\n.globl sim_ctx_switch_raw\n.type sim_ctx_switch_raw,@function\nsim_ctx_switch_raw:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  retq\n"
        ".size sim_ctx_switch_raw, .-sim_ctx_switch_raw\n"
        ".globl sim_ctx_start\n.type sim_ctx_start,@function\nsim_ctx_start:\n"
        "  movq %r12, %rdi\n  callq *%r13\n  ud2\n.size sim_ctx_start, .-sim_ctx_start\n");
#elif defined(__x86_64__) && defined(_WIN32)
__asm__(".text\n.globl sim_ctx_switch_raw\n.def sim_ctx_switch_raw\n.scl 2\n.type 32\n.endef\nsim_ctx_switch_raw:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  retq\n"
        ".globl sim_ctx_start\n.def sim_ctx_start\n.scl 2\n.type 32\n.endef\nsim_ctx_start:\n"
        "  movq %r12, %rdi\n  callq *%r13\n  ud2\n");
#elif defined(__aarch64__)
/* AArch64 (L-ARM.5): AAPCS64's callee-saved registers, x19-x30 (x29 the frame, x30 the return address) and the low
 * halves of v8-v15 (d8-d15), stored in a 160-byte frame on the running stack; a new context's frame holds x19 = arg,
 * x20 = entry, x30 = sim_ctx_start, the rest zero (sim_ctx_make). The frame keeps sp 16-byte aligned. */
__asm__(".text\n.globl sim_ctx_switch_raw\n.type sim_ctx_switch_raw,%function\nsim_ctx_switch_raw:\n"
        "  sub sp, sp, #160\n"
        "  stp d8, d9, [sp, #0]\n  stp d10, d11, [sp, #16]\n  stp d12, d13, [sp, #32]\n  stp d14, d15, [sp, #48]\n"
        "  stp x19, x20, [sp, #64]\n  stp x21, x22, [sp, #80]\n  stp x23, x24, [sp, #96]\n  stp x25, x26, [sp, #112]\n"
        "  stp x27, x28, [sp, #128]\n  stp x29, x30, [sp, #144]\n"
        "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
        "  ldp d8, d9, [sp, #0]\n  ldp d10, d11, [sp, #16]\n  ldp d12, d13, [sp, #32]\n  ldp d14, d15, [sp, #48]\n"
        "  ldp x19, x20, [sp, #64]\n  ldp x21, x22, [sp, #80]\n  ldp x23, x24, [sp, #96]\n  ldp x25, x26, [sp, #112]\n"
        "  ldp x27, x28, [sp, #128]\n  ldp x29, x30, [sp, #144]\n"
        "  add sp, sp, #160\n  ret\n"
        ".size sim_ctx_switch_raw, .-sim_ctx_switch_raw\n"
        ".globl sim_ctx_start\n.type sim_ctx_start,%function\nsim_ctx_start:\n"
        "  mov x0, x19\n  blr x20\n  brk #0\n.size sim_ctx_start, .-sim_ctx_start\n");
#endif

void sim_ctx_make(sim_ctx *c, void *lo, void *hi, void (*entry)(void *), void *arg)
{
    uint64_t *sp = (uint64_t *)((uintptr_t)hi & ~(uintptr_t)15);
#if defined(__aarch64__)
    /* sim_ctx_switch_raw's frame, lowest address first: d8-d15, x19-x28, x29, x30 */
    sp -= 20;
    for (int i = 0; i < 20; i++)
        sp[i] = 0;
    sp[8] = (uint64_t)(uintptr_t)arg;            /* x19 */
    sp[9] = (uint64_t)(uintptr_t)entry;          /* x20 */
    sp[19] = (uint64_t)(uintptr_t)sim_ctx_start; /* x30: the ret's target */
    c->sp = sp;
    c->stack_lo = lo, c->stack_hi = hi;
#ifdef SIM_CTX_TSAN
    c->fiber = __tsan_create_fiber(0);
#endif
    return;
#endif
    *--sp = (uint64_t)(uintptr_t)sim_ctx_start; /* the ret's target: after it the stack is 16-aligned for the call */
    *--sp = 0;                                  /* rbp */
    *--sp = 0;                                  /* rbx */
    *--sp = (uint64_t)(uintptr_t)arg;           /* r12 */
    *--sp = (uint64_t)(uintptr_t)entry;         /* r13 */
    *--sp = 0;                                  /* r14 */
    *--sp = 0;                                  /* r15 */
    c->sp = sp;
    c->stack_lo = lo, c->stack_hi = hi;
#ifdef SIM_CTX_TSAN
    c->fiber = __tsan_create_fiber(0);
#endif
}

void sim_ctx_switch(sim_ctx *from, sim_ctx *to)
{
    sim_os_stack_bounds(from, to);
#ifdef SIM_CTX_TSAN
    /* (TSan follows the switch: the context left is the fiber running now, the one entered its own) */
    from->fiber = __tsan_get_current_fiber();
    __tsan_switch_to_fiber(to->fiber, 0);
#endif
    sim_ctx_switch_raw(&from->sp, to->sp);
}

/* sim_call_on_stack(top, fn, arg): fn(arg) with the stack pointer at top (16-byte aligned), then back. */
#if defined(__x86_64__) && !defined(_WIN32)
__asm__(".text\n.globl sim_call_on_stack\n.type sim_call_on_stack,@function\nsim_call_on_stack:\n"
        "  pushq %rbp\n  movq %rsp, %rbp\n  movq %rdi, %rsp\n  andq $-16, %rsp\n  movq %rdx, %rdi\n"
        "  callq *%rsi\n  movq %rbp, %rsp\n  popq %rbp\n  retq\n.size sim_call_on_stack, .-sim_call_on_stack\n");
#elif defined(__x86_64__) && defined(_WIN32)
/* Windows: the raw switch, SysV's registers as on Linux (the program's own functions take SysV's convention on Windows
 * too: tools/winabi.py); sim_os_win.c's sim_call_on_stack sets the thread's stack bounds around it. The unwind
 * directives give the frame its unwind data (rbp the frame), so a stack walk from the sim's stack reaches the host's. */
__asm__(".text\n.globl sim_call_on_stack_raw\n.def sim_call_on_stack_raw\n.scl 2\n.type 32\n.endef\n"
        ".seh_proc sim_call_on_stack_raw\nsim_call_on_stack_raw:\n"
        "  pushq %rbp\n  .seh_pushreg %rbp\n  movq %rsp, %rbp\n  .seh_setframe %rbp, 0\n  .seh_endprologue\n"
        "  movq %rdi, %rsp\n  andq $-16, %rsp\n  movq %rdx, %rdi\n"
        "  callq *%rsi\n  nop\n  movq %rbp, %rsp\n  popq %rbp\n  retq\n.seh_endproc\n");
#elif defined(__aarch64__)
__asm__(".text\n.globl sim_call_on_stack\n.type sim_call_on_stack,%function\nsim_call_on_stack:\n"
        "  stp x29, x30, [sp, #-16]!\n  mov x29, sp\n  and x0, x0, #-16\n  mov sp, x0\n  mov x0, x2\n"
        "  blr x1\n  mov sp, x29\n  ldp x29, x30, [sp], #16\n  ret\n.size sim_call_on_stack, .-sim_call_on_stack\n");
#else
#error "sim_call_on_stack: x86-64 and AArch64 only"
#endif

/* SIM_NZ's and SIM_NZW's cold halves (sim_mem.h): a read at NULL plus k is guest address k, the arena's read-only low
 * page (zeros, as Dolphin answers); a write there goes to a host sink (Dolphin drops it). Silent: a parameter's check
 * is made at the function's entry whether or not the function then reads through it. */
static uint8_t s_low_sink[2 * SIM_LOW];
const void *sim_low_page(const void *p) { return ppc_mem_bias + (uintptr_t)p; }
void *sim_low_sink(const void *p) { return s_low_sink + (uintptr_t)p; }
