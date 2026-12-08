/* sim_mem.h: the native sim's memory rule (README.md, "The memory rule"). Memory holds the console's bytes;
 * C values are host values. Every load or store of retail memory goes through these functions, and the
 * generated tree (port/native/portable) emits them; the hand C of port/native/ppc uses them too.
 *
 *   retail memory   the arena (guest 0x80000000.., the data window, the locked cache at 0xE0000000), the sim's
 *                   own stack (also in the window, sim_arena.h): big-endian words, pointers as 32-bit guest
 *                   addresses (0 = NULL), function pointers as the retail code address
 *   host values     scalar locals and parameters whose address is never taken, and every rvalue: host order,
 *                   host pointers (64-bit), host function pointers
 *
 * SIM_MEMORY_BIG_ENDIAN (1 by default) is the one place the byte order is decided. 0 (host order in memory) is
 * kept for a speed comparison only: the snapshot route and the game's own loaders need 1 (README.md).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef SIM_MEM_H
#define SIM_MEM_H
#include <stdint.h>
#include "sim_inst.h"   /* SIM_INST: a race's own host statics */
#include "sim_lc.h"     /* the locked cache's record (below) */
#ifdef __cplusplus
extern "C" {
#endif

#ifndef SIM_MEMORY_BIG_ENDIAN
#define SIM_MEMORY_BIG_ENDIAN 1
#endif

/* The host address of guest address 0 (stage 1's ppc_mem.h declares the same symbol: one bias for both). The
 * window behind it is 4 GiB reserved; the arena's parts are committed at their guest addresses (sim_arena.c). */
extern __thread uint8_t *ppc_mem_bias;

/* SIM_BIAS: the base as the memory rule's functions below read it. In the game's own code (the generated tree, whose
 * flags carry -DSIM_BIAS_ONCE: sim/build.sh TREE_FLAGS, and stage 1's hand C, which defines it before its includes)
 * it is read ONCE A FUNCTION (render1-vk66): an asm load with no side effects and no memory operand, which the compiler
 * treats as a value of its address alone, so it keeps one read where every call used to force a reload from the thread's
 * slot (36 reloads in fn_1_18214, and the values around them; what-made-it-run.md section 8.3). Exact because nothing
 * inside the game's code changes the running thread's base: only host code does (sim_arena_use between jobs, the
 * rollback worker's and the lanes' threads at their start, app_races.c's switch of races, menu.c's reads of another
 * race's memory), and each such change either happens outside any frame of the game's code or is undone before the
 * game's code it called returns; a frame of the game's code suspended by a switch of races (app_races.c run) is
 * resumed only with its own race's base set again. Host code keeps the plain read: it writes the base itself, and the
 * compiler would carry a value read before such a write past it. SIM_BIAS_PLAIN (a measuring build only: the bench's
 * forms) keeps the plain read in the game's code too. */
#if defined(SIM_BIAS_ONCE) && !defined(SIM_BIAS_PLAIN) && !defined(ppc_mem_bias) && !defined(__cplusplus) && \
    (defined(__x86_64__) || defined(__aarch64__))
static inline __attribute__((always_inline)) uint8_t *sim_bias_once(void)
{
    uint8_t *b;
#if defined(__x86_64__) && defined(__ELF__)
    /* (the program is an executable and ppc_mem_bias is its own: the local-exec form, one instruction) */
    __asm__("movq %%fs:ppc_mem_bias@tpoff, %0" : "=r"(b));
#elif defined(__x86_64__)
    __asm__("movq (%1), %0" : "=r"(b) : "r"(&ppc_mem_bias));
#else
    __asm__("ldr %0, [%1]" : "=r"(b) : "r"(&ppc_mem_bias));
#endif
    return b;
}
#define SIM_BIAS (sim_bias_once())
#else
#define SIM_BIAS ppc_mem_bias
#endif

/* The window's alignment: it starts at a 4 GiB boundary (sim_arena_open checks it), so the low 32 bits of a host
 * pointer into it are its guest address. Where a call's two sides disagree on a parameter's width (the decomp
 * declares a handler's parameter `int` and its dispatcher passes a pointer, or a function pointer's type differs
 * from the function behind it), the narrow side receives the guest address, as retail's register held. The other
 * way round (a 32-bit address arriving where a host pointer is read) is still wrong and is fixed at the site. */

/* A pointer as retail memory holds it (a struct member, an array element, a global): its guest address. */
typedef uint32_t sim_ptr32;

#define SIM_INLINE static inline __attribute__((always_inline))

#if SIM_MEMORY_BIG_ENDIAN
#define SIM_SWAP16(v) __builtin_bswap16(v)
#define SIM_SWAP32(v) __builtin_bswap32(v)
#define SIM_SWAP64(v) __builtin_bswap64(v)
#else
#define SIM_SWAP16(v) (v)
#define SIM_SWAP32(v) (v)
#define SIM_SWAP64(v) (v)
#endif

/* ---- a pointer made from guest 0 ----
 * Guest 0 is NULL as a host pointer (sim_host), so C's null tests stay the game's. The console has no such split: a
 * NULL object's field or element is guest address k, and Dolphin answers a read of it with 0 (the arena maps its low
 * 64 KiB as read-only zeros). Two rules of the generator say so:
 * - an address computed from an integer, `(u8 *)x + k` and `((u8 *)x)[i]` (memrule.py class mem-addr), is SIM_PA:
 *   guest 0 at the arena's base, never NULL (fn_8003B8A8's Huffman lookup);
 * - a pointer read from memory only to be read through (`a->b->c`) is SIM_LDPA, the guest address at the arena's base
 *   (class mem-null; the value is not kept, so no null test sees it), and so is a guest value cast to be read through;
 * - a read through any other pointer value (class mem-null) reads through SIM_NZ(value): whether a parameter, a local
 *   or a result is NULL is known only when it runs (fn_1_557C4(NULL), whose callee reads `value + 8`; fn_800756B0's
 *   copy from `&arg1->unk_C` with arg1 NULL). A host pointer below SIM_LOW is never a host object (both systems leave
 *   the first 64 KiB unmapped): it is NULL plus k, guest address k. The check is one compare a pointer value (the
 *   compiler merges the checks of one value's fields: sim_low_page is `const`, the arena's base does not move while
 *   the game runs); a check at every load cost 24% of a step (port/native/app/README.md, "Guest 0").
 * A store through NULL plus k goes through SIM_NZW: Dolphin drops it (the recomp's MMU: an unmapped write is ignored),
 * so it lands in a host sink (sim_low_sink), never the arena; reads there stay zeros. SIM_A of NULL plus k is guest k
 * (sim_guest). */
#define SIM_LOW 0x10000u
const void *sim_low_page(const void *p) __attribute__((const, cold));
void *sim_low_sink(const void *p) __attribute__((const, cold));
#define SIM_NZ(p)                                                                                                     \
    ({                                                                                                               \
        __typeof__(p) sim_nz_p_ = (p);                                                                               \
        __builtin_expect((uintptr_t)sim_nz_p_ < SIM_LOW, 0) ? (__typeof__(p))sim_low_page(sim_nz_p_) : sim_nz_p_;     \
    })
#define SIM_NZW(p)                                                                                                    \
    ({                                                                                                               \
        __typeof__(p) sim_nzw_p_ = (p);                                                                              \
        __builtin_expect((uintptr_t)sim_nzw_p_ < SIM_LOW, 0) ? (__typeof__(p))sim_low_sink(sim_nzw_p_) : sim_nzw_p_;  \
    })

/* ---- the locked cache's record (per-machine rollback: port/native/app/app_partial.cpp) ----
 * While the game's thread runs a batch of the machines' task, the cache's first 16 KiB (guest 0xE0000000, the scratch
 * the game uses) are a buffer of the host's (the recomp adapter's lane cache), and the arena's own pages are
 * inaccessible: an access through these functions is recorded (which bytes a job read before it wrote them, and
 * their values; which it wrote) and served from the buffer; any other access of the scratch in a batch faults, and the
 * fault makes the batch's jobs from then on run in every later run of their step. The arena's window is at a 4 GiB
 * boundary, so a host pointer's low 32 bits are its guest address: the test is on those, then the batch's scratch is
 * compared whole (another arena's cache, a background race's or the rollback worker's, is never the batch's). Only a
 * unit compiled with SIM_LC_TRACKED has the test (sim/lc-tracked.tsv names them): a test at every access of every
 * unit made the steps three times as slow (m283: 134 -> 483 us median), so the others' accesses of the scratch in a
 * batch fault. */
extern SIM_THREAD uint8_t *sim_lc_from;   /* the running thread's batch's scratch in its arena (NULL: no batch) */
extern SIM_THREAD uint8_t *sim_ab_side;   /* a measuring build's side (ppc_mem.c; fastbuild.py FASTBUILD_LC_AB) */
void *sim_lc_at(const void *p, unsigned size, int write) __attribute__((cold));
/* The record itself (app_partial.cpp's lane, through sim_lc_rec): the batch's buffer, and a nibble a word of it (bit i
 * its byte i) for the bytes written and for the bytes read before written. The record's function (sim_lc_at, LaneAt) is
 * called only for an access that adds to the record's lists: a word's first touch, or a read of a byte neither read nor
 * written yet. Every other access of the batch's scratch is served inline below, setting at most the written bits of a
 * word already touched, which is all LaneAt does for it: the record is the same. Through the two calls at every access
 * (Loop Cross, 30 machines: 63 000 a step) the record was a third of the step (2026-11-18). */
/* The lanes' audit (a measuring build: FASTBUILD_SIM_DEFS=-DSIM_MEM_AUDIT, port/native/app/app_lanes.cpp "The
 * audit"): every access of game memory by the tree, sim/ and ppc/ goes to sim_audit_at (ppc_mem.c, never inlined: the
 * access's own place is its return address), which tells the host's hook. Off in every other build: nothing. */
#if defined(SIM_MEM_AUDIT)
void sim_audit_at(const void *p, unsigned n, int w) __attribute__((noinline));
#define SIM_AUDIT(p, n, w) sim_audit_at((p), (n), (w))
#else
#define SIM_AUDIT(p, n, w) ((void)0)
#endif
#if !defined(SIM_LC_TRACKED) && !defined(SIM_MEM_AUDIT)
#define SIM_LC(p, n, w) ((void *)(uintptr_t)(p))
#define sim_lc_span(p, n, w) ((void *)(uintptr_t)(p))
#elif !defined(SIM_LC_TRACKED)
#define SIM_LC(p, n, w) ({ const void *sim_au_ = (p); SIM_AUDIT(sim_au_, (n), (w)); (void *)(uintptr_t)sim_au_; })
#define sim_lc_span(p, n, w) SIM_LC((p), (n), (w))
#else
SIM_INLINE void *sim_lc_access(const void *p, unsigned n, int w)
{
    uint8_t *from;
    SIM_AUDIT(p, n, w);
    if (__builtin_expect((uint32_t)(uintptr_t)p - 0xE0000000u >= 0x4000u, 1) || (from = sim_lc_from) == 0)
        return (void *)(uintptr_t)p;
    const uintptr_t off = (uintptr_t)((const uint8_t *)p - from);
    uint8_t *const lane = sim_lc_rec->lane, *const written = sim_lc_rec->written, *const read = sim_lc_rec->read;
    const unsigned in = (unsigned)off & 3u, wd = (unsigned)(off >> 2);
    if (off < 0x4000u && n <= 4u && in + n <= 4u) {
        const uint8_t m = (uint8_t)(((1u << n) - 1u) << in), seen = (uint8_t)(written[wd] | read[wd]);
        if (w && seen != 0) {
            written[wd] |= m;
            return lane + off;
        }
        if (!w && (m & ~seen) == 0)
            return lane + off;
    } else if (n == 8u && in == 0 && off <= 0x4000u - 8u) {
        const uint8_t a = (uint8_t)(written[wd] | read[wd]),
                      b = (uint8_t)(written[wd + 1] | read[wd + 1]);
        if (w && a != 0 && b != 0) {
            written[wd] = written[wd + 1] = 0xF;
            return lane + off;
        }
        if (!w && (a & b) == 0xF)
            return lane + off;
    }
    return sim_lc_at(p, n, w);
}
#define SIM_LC(p, n, w) sim_lc_access((p), (n), (w))
/* n bytes at p (n a multiple of 4, at most 0x4000) as one access of whole words: where to read or write them when
 * every one of the words is one sim_lc_access serves inline (a write: each word touched already; a read: each word's
 * four bytes read or written already), a write's words then marked written as sim_lc_access marks them word by word;
 * NULL, nothing marked, when one is not or p is not word-aligned in the batch's scratch (the caller then goes word by
 * word, through sim_lc_access). Outside a batch's scratch: p. */
SIM_INLINE void *sim_lc_span(const void *p, unsigned n, int w)
{
    uint8_t *from;
    SIM_AUDIT(p, n, w);
    if (__builtin_expect((uint32_t)(uintptr_t)p - 0xE0000000u >= 0x4000u, 1) || (from = sim_lc_from) == 0)
        return (void *)(uintptr_t)p;
    const uintptr_t off = (uintptr_t)((const uint8_t *)p - from);
    if (off >= 0x4000u || n > 0x4000u - off || (off & 3u) != 0)
        return 0;
    uint8_t *const written = sim_lc_rec->written, *const read = sim_lc_rec->read;
    const unsigned wd = (unsigned)(off >> 2), k = n >> 2;
    for (unsigned i = 0; i < k; i++) {
        const uint8_t seen = (uint8_t)(written[wd + i] | read[wd + i]);
        if (w ? seen == 0 : seen != 0xF)
            return 0;
    }
    if (w)
        for (unsigned i = 0; i < k; i++)
            written[wd + i] = 0xF;
    return sim_lc_rec->lane + off;
}
/* The game's memset in a tracked unit goes through the record too when it fills the batch's scratch (the fast fill
 * fn_800793D4 clears its cache buffer with it, then stores it out with LCStoreBlocks): a fill through the C library
 * was an access the record did not see, so it faulted and every later job of the batch ran in every run again
 * (ppc_mem.c sim_lc_memset). Any other memset is the C library's. */
#define memset sim_lc_memset
/* ... and its memcpy (fn_1_8A1B4 copies a course frame's block into its record in the scratch with it). No prototype
 * here: each unit declares the two as the decomp spells them (u8 * or void *, const or not, u32 or unsigned int), and
 * that declaration becomes the one of these names (ppc_mem.c defines them; the same calling convention for each) */
#define memcpy sim_lc_memcpy
#endif
#if defined(SIM_MEM_AUDIT) && !defined(SIM_LC_TRACKED) && defined(PORTABLE_DEVICES)
/* (the audit: a tree unit's memset and memcpy through ppc_mem.c's, which tell the audit what they reach) */
#define memset sim_lc_memset
#define memcpy sim_lc_memcpy
#endif
/* a struct or union copied whole from (SIM_LCR) or into (SIM_LCW) memory: the generator spells its place so
 * (portable/memrule.py record_place); the place itself, or in a tracked unit (and the audit's build) the place
 * through SIM_LC */
#if !defined(SIM_LC_TRACKED) && !defined(SIM_MEM_AUDIT)
#define SIM_LCR(...) (__VA_ARGS__)
#define SIM_LCW(...) (__VA_ARGS__)
#else
#define SIM_LCR(...) (*(__typeof__(__VA_ARGS__) *)SIM_LC(&(__VA_ARGS__), sizeof(__VA_ARGS__), 0))
#define SIM_LCW(...) (*(__typeof__(__VA_ARGS__) *)SIM_LC(&(__VA_ARGS__), sizeof(__VA_ARGS__), 1))
#endif

/* ---- scalars: p is a host pointer into retail memory ---- */
SIM_INLINE uint8_t sim_ld8(const void *p) { return *(const uint8_t *)SIM_LC(p, 1, 0); }
SIM_INLINE uint16_t sim_ld16(const void *p) { uint16_t v; __builtin_memcpy(&v, SIM_LC(p, 2, 0), 2); return SIM_SWAP16(v); }
SIM_INLINE uint32_t sim_ld32(const void *p) { uint32_t v; __builtin_memcpy(&v, SIM_LC(p, 4, 0), 4); return SIM_SWAP32(v); }
SIM_INLINE uint64_t sim_ld64(const void *p) { uint64_t v; __builtin_memcpy(&v, SIM_LC(p, 8, 0), 8); return SIM_SWAP64(v); }
SIM_INLINE float sim_ldf(const void *p) { uint32_t v = sim_ld32(p); float f; __builtin_memcpy(&f, &v, 4); return f; }
SIM_INLINE double sim_ldd(const void *p) { uint64_t v = sim_ld64(p); double d; __builtin_memcpy(&d, &v, 8); return d; }
SIM_INLINE void sim_st8(void *p, uint8_t v) { *(uint8_t *)SIM_LC(p, 1, 1) = v; }
SIM_INLINE void sim_st16(void *p, uint16_t v) { v = SIM_SWAP16(v); __builtin_memcpy(SIM_LC(p, 2, 1), &v, 2); }
SIM_INLINE void sim_st32(void *p, uint32_t v) { v = SIM_SWAP32(v); __builtin_memcpy(SIM_LC(p, 4, 1), &v, 4); }
SIM_INLINE void sim_st64(void *p, uint64_t v) { v = SIM_SWAP64(v); __builtin_memcpy(SIM_LC(p, 8, 1), &v, 8); }
SIM_INLINE void sim_stf(void *p, float f) { uint32_t v; __builtin_memcpy(&v, &f, 4); sim_st32(p, v); }
SIM_INLINE void sim_std(void *p, double d) { uint64_t v; __builtin_memcpy(&v, &d, 8); sim_st64(p, v); }

/* ---- pointers ---- */
/* A host pointer outside the window has no guest address: storing one is a fault of the sim build, never
 * silently truncated (sim_arena.c reports it and stops). */
void sim_mem_fault(const char *what, uint64_t value);

/* (the base is read before the test: a read on every path is one the next read of the function merges with) */
SIM_INLINE void *sim_host(uint32_t a) { uint8_t *const b = SIM_BIAS; return a ? (void *)(b + a) : (void *)0; }
SIM_INLINE uint32_t sim_guest(const void *p)
{
    const uint8_t *const b = SIM_BIAS;
    if ((uintptr_t)p < SIM_LOW)
        return (uint32_t)(uintptr_t)p;          /* NULL, or NULL plus k: guest k (SIM_NZ) */
    uint64_t d = (uint64_t)((const uint8_t *)p - b);
    if (__builtin_expect(d == 0 || d > 0xFFFFFFFFu, 0))
        sim_mem_fault("a host pointer outside the arena's window stored to retail memory", (uint64_t)(uintptr_t)p);
    return (uint32_t)d;
}
#define SIM_P(T, a) ((T *)sim_host(a))                  /* guest address -> host pointer (0 -> NULL) */
#define SIM_A(p) sim_guest(p)                           /* host pointer -> guest address (NULL -> 0) */
/* An address the game computes from an integer, `(u8 *)x + k` (class mem-addr): guest 0 is the arena's
 * base, not NULL, so `x + k` with x = 0 reads guest address k as on the console (the arena maps its low
 * 64 KiB as read-only zeros, as Dolphin answers an unmapped read with 0; a store there still faults). */
#define SIM_PA(T, a) ((T *)(SIM_BIAS + (uint32_t)(a)))
#define SIM_LDP(T, lv) SIM_P(T, sim_ld32(&(lv)))        /* read a pointer-typed lvalue of retail memory */
#define SIM_LDPA(T, lv) SIM_PA(T, sim_ld32(&(lv)))      /* one read only to be read through (mem-null): guest 0 too */
#define SIM_STP(lv, p) sim_st32(&(lv), SIM_A(p))        /* write one */
/* p + i with an unsigned 32-bit i, as MWCC computes it: the address modulo 2^32 (memrule.py index32, class mem-index).
 * The window is at a 4 GiB boundary, so a pointer into it keeps its high half and its low half is the guest address:
 * keys[count - 1] with a count of 0 is the element before keys (fn_1_7AA50), and a small pointer plus a guest address
 * (fn_800657F4's `(u8 *)offset + (base + 0x491)`) is that address, as on the console (a read's p is SIM_NZ: NULL
 * plus a guest address too). p is evaluated once. A p below SIM_LOW is NULL plus k (SIM_P of a small integer, guest 0
 * included: fn_80064FDC's `v1 = (u8 *)(slot << 4)` then `v1 + base`, slot 0 for the common sound pack): the high half
 * is then the arena's, so the sum is guest k + i there, as on the console. Every other host pointer keeps its own. */
#define SIM_AT(p, i)                                                                                                  \
    ({                                                                                                               \
        __typeof__(&(p)[0]) sim_at_p_ = &(p)[0];                                                                     \
        const uintptr_t sim_at_b_ = (uintptr_t)SIM_BIAS;                                                             \
        (__typeof__(sim_at_p_))(((uintptr_t)sim_at_p_ < SIM_LOW ? sim_at_b_                                          \
                                                                 : (uintptr_t)sim_at_p_ - (uint32_t)(uintptr_t)sim_at_p_) + \
                                (uint32_t)((uint32_t)(uintptr_t)sim_at_p_ + (uint32_t)(i) * (uint32_t)sizeof(*sim_at_p_))); \
    })

/* ---- function pointers: memory holds the retail code address; sim_fntab.c maps it ---- */
typedef void (*sim_fn_any)(void);
sim_fn_any sim_fn_host(uint32_t retail);           /* a retail code address -> the native function (0 -> NULL); unknown: fault */
uint32_t sim_fn_guest(sim_fn_any fn);              /* the native function -> its retail address (NULL -> 0); unknown: fault */
#define SIM_FN(T, a) ((T)sim_fn_host(a))
#define SIM_FA(fn) sim_fn_guest((sim_fn_any)(fn))
uint32_t sim_fn_guest_at(const void *at);           /* a host code address -> the generated function it lies in: fn_800xxxxx's address, or (M << 24) | offset for fn_M_XXXXX (0 none) */

/* ---- globals: every global of the sim is retail memory at its retail address ---- */
#define SIM_G(T, guest_addr) (*(T *)(SIM_BIAS + (uint32_t)(guest_addr)))
/* The arena's instance page (sim_arena.h SIM_ARENA_INST): what the game's code needs to find its own memory, kept in
 * that memory. Host words at a place of the window that is no console range, so they are the arena's and, through
 * ppc_mem_bias, the running thread's: a race's own without a copy at a switch of races, and the rollback worker's own
 * on its threads (sim_inst.h, "What the code of a step may keep outside the arena"). No race state: a rollback, a
 * snapshot and a replay hold none of it. */
#define SIM_ARENA_INST 0x90200000u
#define SIM_ARENA_INST_SIZE 0x00001000u
/* main.rel's sections as the loader placed them (from the module's header in the arena, sim_arena.c):
 * lbl_1_<section>_<off> is at sim_rel_section[k] + off. Index k is the REL section number. 32 words at the page's
 * start. */
#define sim_rel_section ((uint32_t *)(void *)(SIM_BIAS + SIM_ARENA_INST))
#define SIM_REL(T, k, off) SIM_G(T, sim_rel_section[k] + (uint32_t)(off))
/* Another module's sections (simset.MODULE_NUMBER: every fze.*.rel the program runs, 3 fze.customize.rel to 17
 * fze.interview.rel), as the game's loader placed them (the native OSLink, port/native/app/app_module.c, sets them; 0
 * while the module is not loaded: a read then faults low): lbl_<module>_<section>_<off> is at
 * sim_module_section[module][k] + off. Rows of 32 words after main.rel's, one per module id 0..29 at +0x80; the
 * mapping below in row 30's place (native/origgame, 2026-11-18: it was in row 16's, and fze.profile.rel, the game's
 * Pilot Profiles, is module 16) */
#define sim_module_section ((uint32_t (*)[32])(void *)(SIM_BIAS + SIM_ARENA_INST + 0x80u))
#define SIM_MODULES 30u                                   /* the ids a row is for: 0..29 */
#define SIM_MODULE_ROW_FREE(id) ((id) < SIM_MODULES)      /* a module id with a row of its own */
#define SIM_RELM(T, mod, k, off) SIM_G(T, sim_module_section[mod][k] + (uint32_t)(off))
/* The game's page-table mapping of a part of main memory at a second address (the machine table: fn_800074C4,
 * port/native/app/app_os.c), which a step site carries main memory's stores into: where the view is, what it shows,
 * its size, whether the game protected it. Four words after the section tables. */
typedef struct {
    uint32_t va, pa, size, is_protected;
} sim_arena_map;
#define SIM_ARENA_MAP ((sim_arena_map *)(void *)(SIM_BIAS + SIM_ARENA_INST + 0xF80u))
_Static_assert(0x80u + SIM_MODULES * 32u * 4u == 0xF80u && 0xF80u + sizeof(sim_arena_map) <= SIM_ARENA_INST_SIZE,
               "the section tables and the mapping fit the instance page (the mapping in row 30's place)");

/* ---- bitfields: MWCC allocates from the most significant bit of the unit (big-endian bit order) ---- */
SIM_INLINE uint32_t sim_bf_get32(const void *unit, unsigned msb, unsigned width)
{
    return (sim_ld32(unit) << msb) >> (32u - width);
}
SIM_INLINE int32_t sim_bf_gets32(const void *unit, unsigned msb, unsigned width)
{
    return (int32_t)(sim_ld32(unit) << msb) >> (32u - width);
}
SIM_INLINE void sim_bf_set32(void *unit, unsigned msb, unsigned width, uint32_t v)
{
    uint32_t m = (0xFFFFFFFFu >> (32u - width)) << (32u - msb - width);
    sim_st32(unit, (sim_ld32(unit) & ~m) | ((v << (32u - msb - width)) & m));
}

#ifdef __cplusplus
}
#endif
#endif
