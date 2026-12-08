# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Our names: every spelling the generated tree uses that the decomp does not.

The decomp's files are never edited; what we call things lives here. `ppc_*` names are stage 1's
(port/native/ppc, the exact-float helpers and the matrix library in C); the generated tree only calls them.
"""
from __future__ import annotations

# MWCC intrinsics -> the exact helpers of ppc/ppc_ops.h
INTRINSICS = {
    "__fmadds": "ppc_fmadds", "__fmsubs": "ppc_fmsubs", "__fnmadds": "ppc_fnmadds", "__fnmsubs": "ppc_fnmsubs",
    "__fmadd": "ppc_fmadd", "__fmsub": "ppc_fmsub", "__fnmadd": "ppc_fnmadd", "__fnmsub": "ppc_fnmsub",
    "__fabs": "ppc_fabs", "__fabsf": "ppc_fabsf", "__fnabs": "ppc_fnabs",
    "__frsqrte": "ppc_frsqrte", "__fres": "ppc_fres",
    "__rlwinm": "ppc_rlwinm", "__rlwnm": "ppc_rlwnm", "__rlwimi": "ppc_rlwimi",
    "__cntlzw": "ppc_cntlzw",
    "__lwbrx": "ppc_lwbrx", "__lhbrx": "ppc_lhbrx", "__stwbrx": "ppc_stwbrx", "__sthbrx": "ppc_sthbrx",
    "__abs": "ppc_abs", "__labs": "ppc_abs",
}
# the names the stage-0/1 boundary fixed (owner's brief); any other ppc_ name the tree needs is reported
AGREED = {
    "ppc_fmadds", "ppc_fmsubs", "ppc_fnmadds", "ppc_fnmsubs", "ppc_fabs", "ppc_fctiwz", "ppc_frsqrte", "ppc_fres",
    "ppc_rlwinm", "ppc_cntlzw",
}
MTX_PREFIX = "ppc_mtx_"

# fused multiply-adds: (single?, sign of the product term, sign of the addend) -> helper
#   fmadd  =  a*b + c      fmsub  =  a*b - c      fnmadd = -(a*b + c)      fnmsub = -(a*b - c) = c - a*b
FMA = {
    (True, "madd"): "ppc_fmadds", (True, "msub"): "ppc_fmsubs", (True, "nmadd"): "ppc_fnmadds",
    (True, "nmsub"): "ppc_fnmsubs",
    (False, "madd"): "ppc_fmadd", (False, "msub"): "ppc_fmsub", (False, "nmadd"): "ppc_fnmadd",
    (False, "nmsub"): "ppc_fnmsub",
}
FCTIWZ = "ppc_fctiwz"
# a shift by a count that is not a constant: slw/srw/sraw take the count's low 6 bits, and 32..63 shift every
# bit out (C leaves counts of 32 or more undefined; x86 and AArch64 take 5 bits)
SHIFT = {("<<", False): "ppc_slw", ("<<", True): "ppc_slw", (">>", False): "ppc_srw", (">>", True): "ppc_sraw"}
# The host's C library where the sim set leaves main.dol's to it (simset.HOST_LIBC): its prototypes as the host
# compiles them, with a size as a 32-bit integer (the units pass the retail word). The call edits (memrule.width_edits)
# hold every call to these, as to a definition in the tree: a guest address the decomp's own prototype passes as an
# integer (`u32 memset(u32, u32, u32)`) becomes the host pointer, a pointer result read as an integer the address.
HOST_LIBC_TYPES = {
    "memset": "void *(void *, int, unsigned int)", "memcpy": "void *(void *, const void *, unsigned int)",
    "memmove": "void *(void *, const void *, unsigned int)", "memcmp": "int (const void *, const void *, unsigned int)",
    "memchr": "void *(const void *, int, unsigned int)", "strlen": "unsigned int (const char *)",
    "strcpy": "char *(char *, const char *)", "strncpy": "char *(char *, const char *, unsigned int)",
    "strcat": "char *(char *, const char *)", "strncat": "char *(char *, const char *, unsigned int)",
    "strcmp": "int (const char *, const char *)", "strncmp": "int (const char *, const char *, unsigned int)",
    "strchr": "char *(const char *, int)", "strrchr": "char *(const char *, int)",
    "strstr": "char *(const char *, const char *)", "sprintf": "int (char *, const char *, ...)",
    "snprintf": "int (char *, unsigned int, const char *, ...)", "printf": "int (const char *, ...)",
    "puts": "int (const char *)", "atoi": "int (const char *)", "atof": "double (const char *)", "strtol": "int (const char *, char **, int)",
    "strtoul": "unsigned int (const char *, char **, int)",
}

# 32-bit integer division with a divisor that is not a constant (class divide): the Gekko's divw/divwu, whose result
# for a 0 divisor (and INT_MIN / -1) is a value where x86-64 traps (portable.h; the recomp's emitter gives the same:
# divw 0 or -1 by the dividend's sign, divwu 0). MWCC's remainder is a - (a / b) * b on that quotient.
DIVIDE = {("/", True): "portable_divw", ("/", False): "portable_divwu", ("%", True): "portable_remw",
          ("%", False): "portable_remwu"}
# fctiw rounding toward minus infinity (fpscr.h's fpscr_floor kernel)
FCTIW_FLOOR = "ppc_fctiw_floor"
# a lane of a paired-single load or store with GQR0 (plain floats): the value passes through a register
PSQ_LOAD = "ppc_psq_l"
PSQ_STORE = "ppc_psq_st"
# float -> unsigned 32-bit: retail calls its runtime's __cvt_fp2unsigned (an asm-only DOL function). The units
# that call it by name declare it each their own way, so the casts the pass marks use a name with one type.
FP2UNSIGNED = "ppc_cvt_fp2unsigned"
FP2UNSIGNED_RETAIL = "__cvt_fp2unsigned"

# asm-only functions of the set whose native meaning is mechanical: the generator writes them (src/portable/
# asm_native.c), by the decomp's name. Each with what its assembly does.
ASM_NATIVE = {
    "fn_8000B8AC": (
        "/* 0x8000B8AC: waits until the locked cache's DMA queue (HID2[DMAQL]) holds at most r3 entries and\n"
        " * returns with r3 untouched. There is no DMA queue natively: no wait (stage 1's resolution 10). */\n"
        "unsigned int fn_8000B8AC(unsigned int n) { return n; }\n"),
}

# functions stage 1 writes in C (ppc/ppc_rt.h: main.dol's runtime and SDK pieces; ppc/ppc_rel.h: main.rel
# functions that have no C in the decomp), with the prototypes stage 1 fixed (2026-11-13, its commit 043508f).
# fn_1_163BC and fn_1_15578 left the list at the decomp pin 15729eaa (2026-11-14): the decomp has their C now,
# generated like every unit (their callers use the decomp's prototypes); fn_1_20A5C at the pin d81aab3f0 (2026-11-22).
# The units' own prototypes of these names are dropped (class ppc-decl): every call is held to stage 1's.
STAGE1_DECLS = {
    "ppc/ppc_rt.h": [
        "uint64_t __div2i(uint64_t a, uint32_t b_hi, uint32_t b_lo);",
        "uint32_t __cvt_fp2unsigned(double x);",
        "void PSMTXScale(float *m, float x, float y, float z);",
        "void PSMTXQuat(float *m, const float *q);",
        "int32_t fn_8006FC1C(const char *a, const char *b);",
        "int32_t fn_8006FC5C(const char *a, const char *b, int32_t n);",
    ],
    "ppc/ppc_rel.h": [
        "typedef struct { int32_t type; float time, value, tan_in, tan_out; } ppc_curve_key_t;",
        "float fn_1_9DFB8(int32_t n, const ppc_curve_key_t *keys, int32_t *cache, int32_t flag, float t);",
        "void fn_1_4B6D4(void *pkt, void *state, void *font, float advance);",
        "void fn_1_4B788(void *pkt, void *state, void *font, float advance);",
    ],
}
STAGE1_FUNCTIONS = frozenset(__import__("re").search(r"(\w+)\(", d).group(1)
                             for ds in STAGE1_DECLS.values() for d in ds if not d.startswith("typedef"))

# headers every generated unit includes first
PPC_INCLUDES = ['#include "ppc/ppc_ops.h"', '#include "ppc/ppc_mtx.h"', '#include "ppc/ppc_rt.h"',
                '#include "ppc/ppc_rel.h"']
PORTABLE_INCLUDE = '#include "portable/portable.h"'
# src/portable/memory_rule.c: stage 2's sim_race_step runs the tree only when it is defined
MEMORY_RULE_C = """/* Generated by the portable pass (port/native/portable). Never edited by hand.
 * The tree follows the memory rule (port/native/sim/README.md, "What the generator emits"). */
#include "portable/portable.h"

const int portable_memory_rule = 1;

/* A string literal's retail copy (class mem-string): the first place in the ranges (guest lo, hi pairs, ended by a
 * 0) that holds its bytes and the NUL, at a word boundary first (MWCC aligns a literal to 4), then anywhere. The
 * answer is the place's offset from the first range's start (the literal's place in its module's data: the same in
 * every arena and wherever the module is loaded) under PORTABLE_STR_FOUND, or PORTABLE_STR_HOST for a literal retail
 * does not hold, which is said once and stays the host's. */
uint64_t portable_str_find(const uint32_t *ranges, const char *s, uint32_t n)
{
    for (int pass = 0; pass < 2; pass++)
        for (const uint32_t *r = ranges; r[0] != 0; r += 2) {
            uint32_t step = pass == 0 ? 4u : 1u, a = pass == 0 ? (r[0] + 3u) & ~3u : r[0];
            for (; a + n <= r[1]; a += step)
                if (__builtin_memcmp((const char *)(ppc_mem_bias + a), s, n) == 0)
                    return PORTABLE_STR_FOUND | (uint32_t)(a - ranges[0]);
        }
    __builtin_printf("portable: the string \\"%s\\" is not in retail's data (left the host's)\\n", s);
    return PORTABLE_STR_HOST;
}

/* The host's memory and string functions with a size (portable.h's PORTABLE_LIBC_SIZED): the unit's 32-bit word
 * taken here and handed on zero-extended, as the host's size_t. */
#undef memcpy
#undef memmove
#undef memset
#undef memcmp
#undef memchr
#undef strncpy
#undef strncat
#undef strncmp
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memmove(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memchr(const void *, int, __SIZE_TYPE__);
char *strncpy(char *, const char *, __SIZE_TYPE__);
char *strncat(char *, const char *, __SIZE_TYPE__);
int strncmp(const char *, const char *, __SIZE_TYPE__);
void *portable_memcpy(void *d, const void *s, uint32_t n) { return memcpy(d, s, n); }
void *portable_memmove(void *d, const void *s, uint32_t n) { return memmove(d, s, n); }
void *portable_memset(void *d, int c, uint32_t n) { return memset(d, c, n); }
int portable_memcmp(const void *a, const void *b, uint32_t n) { return memcmp(a, b, n); }
void *portable_memchr(const void *s, int c, uint32_t n) { return memchr(s, c, n); }
char *portable_strncpy(char *d, const char *s, uint32_t n) { return strncpy(d, s, n); }
char *portable_strncat(char *d, const char *s, uint32_t n) { return strncat(d, s, n); }
int portable_strncmp(const char *a, const char *b, uint32_t n) { return strncmp(a, b, n); }
"""
# include/portable/portable.h of the generated tree: the memory rule (stage 2's sim_mem.h, on the include path)
PORTABLE_H = """\
/* Generated by the portable pass (port/native/portable). Not the decomp's; never edited by hand. */
#ifndef PORTABLE_PORTABLE_H
#define PORTABLE_PORTABLE_H

/* The memory rule (port/native/sim/README.md, "The memory rule"): retail memory holds the console's bytes, every
 * scalar access of it goes through sim_mem.h, a pointer in memory is a 32-bit guest address (sim_ptr32) and every
 * global is its place in the arena. So every struct has retail's layout and the decomp's CHECK_SIZE /
 * CHECK_OFFSET lines hold. */
#include "sim_mem.h"
#define PORTABLE_RETAIL_LAYOUT 1
/* The unit's host data (the decomp's globals with no retail address) is a race's own: it goes into the race's host
 * state (sim_inst.h, port/native/app/README.md "Two races at once"). SIM_STR_AT's caches are not: section pstr. */
#include "sim_inst.h"
SIM_INST_UNIT

/* Volatile scalars (the memory rule's `vsim_*`): the decomp marks with `volatile` a device's register or port (the GX
 * write-gather pipe at 0xCC008000, the CP, PE, PI and VI registers) and also plain memory whose accesses MWCC must
 * keep in order (a matching mark). Plain accesses of the arena unless the build gives the devices: with
 * PORTABLE_DEVICES the build's portable_devices.h (port/native/gfx) defines each `vsim_*`, by address. */
#ifdef PORTABLE_DEVICES
#include "portable_devices.h"
#else
#define vsim_ld8 sim_ld8
#define vsim_ld16 sim_ld16
#define vsim_ld32 sim_ld32
#define vsim_ld64 sim_ld64
#define vsim_ldf sim_ldf
#define vsim_ldd sim_ldd
#define vsim_st8 sim_st8
#define vsim_st16 sim_st16
#define vsim_st32 sim_st32
#define vsim_st64 sim_st64
#define vsim_stf sim_stf
#define vsim_std sim_std
#endif

/* Bitfields in units of 8 and 16 bits (sim_mem.h has the 32-bit ones): MWCC allocates from the unit's most
 * significant bit. */
SIM_INLINE uint32_t portable_bf_get8(const void *u, unsigned msb, unsigned width)
{ return (uint32_t)(uint8_t)(sim_ld8(u) << msb) >> (8u - width); }
SIM_INLINE int32_t portable_bf_gets8(const void *u, unsigned msb, unsigned width)
{ return (int32_t)((uint32_t)sim_ld8(u) << (24u + msb)) >> (32u - width); }
SIM_INLINE uint32_t portable_bf_get16(const void *u, unsigned msb, unsigned width)
{ return (uint32_t)(uint16_t)(sim_ld16(u) << msb) >> (16u - width); }
SIM_INLINE int32_t portable_bf_gets16(const void *u, unsigned msb, unsigned width)
{ return (int32_t)((uint32_t)sim_ld16(u) << (16u + msb)) >> (32u - width); }
SIM_INLINE void portable_bf_set8(void *u, unsigned msb, unsigned width, uint32_t v)
{
    uint32_t m = (0xFFu >> (8u - width)) << (8u - msb - width);
    sim_st8(u, (uint8_t)((sim_ld8(u) & ~m) | ((v << (8u - msb - width)) & m)));
}
SIM_INLINE void portable_bf_set16(void *u, unsigned msb, unsigned width, uint32_t v)
{
    uint32_t m = (0xFFFFu >> (16u - width)) << (16u - msb - width);
    sim_st16(u, (uint16_t)((sim_ld16(u) & ~m) | ((v << (16u - msb - width)) & m)));
}

/* 32-bit integer division as the Gekko's divw / divwu (class divide): where the divisor is 0, or INT_MIN is divided
 * by -1, the result is what the console's (and the recomp's) gives, not a host trap; the remainder is MWCC's
 * a - (a / b) * b. */
SIM_INLINE int32_t portable_divw(int32_t a, int32_t b)
{ return (b == 0 || ((uint32_t)a == 0x80000000u && b == -1)) ? (a < 0 ? -1 : 0) : a / b; }
SIM_INLINE uint32_t portable_divwu(uint32_t a, uint32_t b) { return b == 0 ? 0u : a / b; }
SIM_INLINE int32_t portable_remw(int32_t a, int32_t b)
{ return (int32_t)((uint32_t)a - (uint32_t)portable_divw(a, b) * (uint32_t)b); }
SIM_INLINE uint32_t portable_remwu(uint32_t a, uint32_t b) { return a - portable_divwu(a, b) * b; }

/* A string literal is retail's own copy in the module's data (the memory rule's class mem-string): found once by
 * its bytes in the unit's ranges (portable_str_find, memory_rule.c), so a literal the game stores or writes into is
 * the arena's, as on the console.
 * What is kept is the literal's offset from the first range's start, never a pointer: a pointer is one arena's
 * (ppc_mem_bias + the address), and the code runs on several threads over arenas of their own (the rollback
 * worker's, port/native/app/app_worker.cpp) and for several races (sim_inst.h), so a pointer kept by whoever came
 * first would send every other's reads and writes into the first one's memory. The offset is the same for all of
 * them, wherever the module is loaded; the pointer is made from the running thread's ppc_mem_bias and the range's
 * start at each use. So the cache is the process's (section pstr, outside the race's host state): each store
 * writes the value any other would (relaxed atomics: no order is needed between them). */
#define PORTABLE_STR_FOUND 0x100000000ull
#define PORTABLE_STR_HOST 0x200000000ull
#if defined(_WIN32)
#define PORTABLE_STR_SECTION ".pstr$m"
#else
#define PORTABLE_STR_SECTION "pstr"
#endif
uint64_t portable_str_find(const uint32_t *ranges, const char *s, uint32_t n);
#define SIM_STR_AT(ranges, s) \\
    ({ static uint64_t portable_s_ __attribute__((section(PORTABLE_STR_SECTION))); \\
       uint64_t portable_a_ = __atomic_load_n(&portable_s_, __ATOMIC_RELAXED); \\
       if (portable_a_ == 0) \\
           __atomic_store_n(&portable_s_, portable_a_ = portable_str_find((ranges), (s), sizeof(s)), __ATOMIC_RELAXED); \\
       portable_a_ == PORTABLE_STR_HOST ? (char *)(s) \\
                                        : (char *)(ppc_mem_bias + (uint32_t)((ranges)[0] + (uint32_t)portable_a_)); })

/* PORTABLE_LIBC_SIZED: the host's memory and string functions with a size (simset.HOST_LIBC) take it as the host's
 * size_t, 64 bits; the units pass the retail 32-bit word (names.HOST_LIBC_TYPES, the decomp's own prototypes). Both
 * native conventions leave a 32-bit argument's upper half undefined, and the compiler may leave a host pointer's high
 * half there: a size made from a pointer difference (`end - (name + len)` over SIM_AT, whose high half the compiler
 * drops from a 32-bit result) reached strncpy as 0x100000015 for 21 and filled 4 GiB (memcard.c fn_1_B22AC, the
 * card's file list: Classic's REPLAY with a saved replay on the card stopped on a write past the arena). So every
 * unit's call names a function of memory_rule.c that takes the 32-bit word and hands it on zero-extended. Its
 * prototype stays the unit's own (the macro renames the name only). */
#define PORTABLE_LIBC_SIZED 1
#ifndef memcpy   /* (a unit the locked cache's record tracks has its own: sim_mem.h's sim_lc_memcpy, a 32-bit size too) */
#define memcpy portable_memcpy
#endif
#ifndef memset   /* (likewise sim_lc_memset) */
#define memset portable_memset
#endif
#define memmove portable_memmove
#define memcmp portable_memcmp
#define memchr portable_memchr
#define strncpy portable_strncpy
#define strncat portable_strncat
#define strncmp portable_strncmp

#endif
"""
