/* app_libc.c: the host's sprintf under the game's calls (the link wraps sprintf: build.sh --wrap).
 *
 * The decomp hands sprintf many strings as integers: names from the game's tables of guest addresses
 * (lbl_1_data_20D1C, the machines' names, read into a u32 or s32) and pointers cast to s32. Natively such a %s
 * argument is a guest address, which the host's sprintf read as a host pointer (a fault, or a buffer overrun when
 * the bytes there happened to be readable). Here every %s argument in main memory's guest range
 * (0x80000000..0x81800000) or the sim's stack (SIM_ARENA_STACK: a local's address, SIM_A of a buffer on it, as
 * fn_1_14EBF8 passes a custom machine's name parts) or presentation memory (SIM_ARENA_PRES: the same on the Garage's
 * own stack, menu_garage.c garage_swap; a custom's first name there faulted the swap) is read as a guest address. No host pointer falls in that range: the program is linked
 * without PIE (its own strings sit below 0x10000000) and the arena's window, the heap and the stacks lie above it.
 * The rest of the format goes to the host's own snprintf one conversion at a time (format_game); a %s is copied by
 * put_text, which holds when the game formats a text onto itself. The game's own vsnprintf
 * (app_game_vsnprintf, under its variadic text functions) is the same.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "app_rt.h"
#include "sim_arena.h"

#define GUEST_LO 0x80000000u
#define GUEST_HI 0x81800000u
#define STACK_LO SIM_ARENA_STACK   /* the sim's stack */
#define STACK_HI (SIM_ARENA_STACK + SIM_ARENA_STACK_SIZE)
#define PRES_LO SIM_ARENA_PRES     /* presentation memory: the Garage's swap and stats run on a stack there */
#define PRES_HI (SIM_ARENA_PRES + SIM_ARENA_PRES_SIZE)
#define GUEST(v) (((v) >= GUEST_LO && (v) < GUEST_HI) || ((v) >= STACK_LO && (v) < STACK_HI) || ((v) >= PRES_LO && (v) < PRES_HI))

static const char *str_arg(const char *p)
{
#if defined(_WIN32)
    /* Windows x64: an int-sized variadic argument from the fifth place on is a 32-bit store into an 8-byte stack slot,
     * its upper half whatever was there; the low half says it (a pointer into the arena's window has its guest
     * address there too: the window is at a 4 GiB boundary) */
    const uintptr_t v = GUEST((uint32_t)(uintptr_t)p) || (uint32_t)(uintptr_t)p == 0 ? (uint32_t)(uintptr_t)p : (uintptr_t)p;
#else
    const uintptr_t v = (uintptr_t)p;
#endif
    if (GUEST(v))
        return (const char *)app_g((uint32_t)v);
    /* 0 (an int 0: on Windows its low half) prints nothing, as on the console: a custom machine's name with no suffix
     * (fn_1_14FEAC's third %s, n = 0 when the booster's flag 0x02 is off) reads "Gladiator Eagle", the launcher's
     * rule (CustomPartTables.NameOf); here it faulted the Garage on Windows (the slot's upper half) */
    return v ? p : "";
}

/* a %s conversion (spec: its text, "%-8.3s"; the stars' values w and pr) of `text` into out (room bytes with the 0,
 * as snprintf: at most room - 1 written and a 0 after them; the whole length returned), by our own copy and never by
 * the host's snprintf: the game formats names onto themselves, sprintf(buf, "%s_0%d.gma", buf, i) (car.c fn_1_80294:
 * every machine's model and texture file), which the console's library and Windows' do in place (the text read where
 * it is written: no change), and glibc's snprintf writes a 0 at the destination's start before it reads an argument:
 * the name read empty there, every such file was "_03.gma" and not on the disc, and no machine was drawn on Linux
 * (2026-11-21). The length is taken first, then the bytes moved (memmove: any overlap), then the padding */
static int put_text(char *out, size_t room, const char *spec, int star_w, int w, int star_p, int pr, const char *text)
{
    int left = 0, has_pr = 0;
    const char *c = spec + 1;
    for (; *c && strchr("-+ #0", *c); c++)
        if (*c == '-')
            left = 1;
    if (*c == '*')
        c++;
    else
        for (w = 0; *c >= '0' && *c <= '9'; c++)
            w = w * 10 + (*c - '0');
    if (*c == '.') {
        has_pr = 1, c++;
        if (*c != '*')
            for (pr = 0; *c >= '0' && *c <= '9'; c++)
                pr = pr * 10 + (*c - '0');
    }
    if (star_w && w < 0)
        left = 1, w = -w;
    if (has_pr && star_p && pr < 0)
        has_pr = 0;
    size_t len = 0;
    while ((!has_pr || len < (size_t)pr) && text[len])
        len++;
    const size_t pad = (size_t)w > len ? (size_t)w - len : 0, lead = left ? 0 : pad, all = len + pad;
    if (room) {
        const size_t fit = room - 1;
        if (lead < fit)
            memmove(out + lead, text, len < fit - lead ? len : fit - lead);   /* (first: the padding may lie on the text) */
        memset(out, ' ', lead < fit ? lead : fit);
        if (left && len < fit)
            memset(out + len, ' ', pad < fit - len ? pad : fit - len);
        out[all < fit ? all : fit] = 0;
    }
    return (int)all;
}

/* the game's formatting: fmt into dst (at most cap bytes with the 0; cap 0 writes nothing), each %s argument read by
 * str_arg, the rest by the host's snprintf one conversion at a time; the length the whole text has, as vsnprintf's */
static int format_game(char *dst, size_t cap, const char *fmt, va_list ap)
{
    size_t n = 0;
#define ROOM (n < cap ? cap - n : 0)
#define PUT1(c) (n + 1 < cap ? (void)(dst[n] = (c)) : (void)0, n++)
    for (const char *f = fmt; *f;) {
        if (*f != '%') {
            const char c = *f++;   /* (taken first: PUT1 reads its argument only while there is room, and a text
                                    * longer than cap then never moved on: the loop spun for good) */
            PUT1(c);
            continue;
        }
        if (f[1] == '%') {
            PUT1('%');
            f += 2;
            continue;
        }
        /* %[flags][width][.precision][length]conversion */
        char spec[32];
        size_t k = 0;
        const char *s = f++;
        while (*f && strchr("-+ #0", *f))
            f++;
        int star_w = 0, star_p = 0, w = 0, pr = 0;
        if (*f == '*')
            star_w = 1, f++;
        while (*f >= '0' && *f <= '9')
            f++;
        if (*f == '.') {
            f++;
            if (*f == '*')
                star_p = 1, f++;
            while (*f >= '0' && *f <= '9')
                f++;
        }
        int lng = 0, hh = 0;
        while (*f && strchr("hlLqjzt", *f)) {
            if (*f == 'l' || *f == 'q' || *f == 'j' || *f == 'z' || *f == 't')
                lng++;
            if (*f == 'h')
                hh++;
            f++;
        }
        const char conv = *f ? *f++ : 0;
        for (const char *c = s; c < f && k + 1 < sizeof spec; c++)
            spec[k++] = *c;
        spec[k] = 0;
        if (star_w)
            w = va_arg(ap, int);
        if (star_p)
            pr = va_arg(ap, int);
        char *out = ROOM ? dst + n : NULL;
        const size_t room = ROOM;
        int r = 0;
#define EMIT(v)                                                                                                        \
    (star_w && star_p ? snprintf(out, room, spec, w, pr, v) : star_w ? snprintf(out, room, spec, w, v)                \
     : star_p ? snprintf(out, room, spec, pr, v) : snprintf(out, room, spec, v))
        switch (conv) {
        case 'd': case 'i': case 'c':
            if (lng >= 2) r = EMIT(va_arg(ap, long long));
            else if (lng == 1) r = EMIT(va_arg(ap, long));
            else r = EMIT(va_arg(ap, int));
            break;
        case 'u': case 'x': case 'X': case 'o':
            if (lng >= 2) r = EMIT(va_arg(ap, unsigned long long));
            else if (lng == 1) r = EMIT(va_arg(ap, unsigned long));
            else r = EMIT(va_arg(ap, unsigned int));
            break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
            r = EMIT(va_arg(ap, double));
            break;
        case 's':
            r = put_text(out, room, spec, star_w, w, star_p, pr, str_arg(va_arg(ap, const char *)));
            break;
        case 'p':
            r = EMIT(va_arg(ap, void *));
            break;
        case 'n':
            *va_arg(ap, int *) = (int)n;
            break;
        default:   /* an unknown conversion: copied as it is */
            for (size_t i = 0; i < k; i++)
                PUT1(spec[i]);
            break;
        }
#undef EMIT
        (void)hh;
        if (r > 0)
            n += (size_t)r;
    }
    if (cap)
        dst[n < cap ? n : cap - 1] = 0;
#undef PUT1
#undef ROOM
    return (int)n;
}

int __wrap_sprintf(char *dst, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = format_game(dst, 0x7FFFFFFF, fmt, ap);
    va_end(ap);
    return n;
}

/* the game's own vsnprintf: its variadic text functions (font.c fn_1_4AE0C, fn_1_4AF64, fn_1_4D784, sel's fn_10_1BFC4,
 * the movie's MWSFSVM_Error, SVM_CallErr, fn_800565FC) format through it (site rows, in place of CodeWarrior's
 * __builtin_va_info and fn_8008077C), so a %s that the decomp passes as a guest word (story.rel's chapter screens:
 * fn_7_33F0's difficulty name, fn_7_3AB0's message, words of its tables) is read as the console reads it */
int app_game_vsnprintf(char *dst, unsigned long cap, const char *fmt, va_list ap)
{
    va_list aq;
    va_copy(aq, ap);
    const int n = format_game(dst, (size_t)cap, fmt, aq);
    va_end(aq);
    return n;
}

/* ---- sscanf (main.dol fn_80082928 over MSL's scanner fn_80082A7C, whose PowerPC va_list the native varargs are
 * not): the link wraps fn_80082928 and the host's sscanf reads each conversion, as sprintf's above. The scanner's
 * rules are C's (MSL's __sformatter is the standard one): white space in the format skips white space in the input,
 * other characters must match, %n counts, a failed conversion ends the scan, -1 for an empty input. The targets are
 * the game's memory (a host pointer into the arena or a guest address, as str_arg): integers are stored in the
 * console's byte order at the width the length says (hh 1, h 2, none or l 4, ll 8), characters as they are. The
 * movie module reads its subtitle tables with "%x" and "%x %x %x", the movie set-up its list with
 * "%d,%d,%d,%d,%255c". A float conversion is not used by the game's callers and stops the program. */
static uint8_t *scan_target(void *p)
{
    const uintptr_t v = (uintptr_t)p;
    if (GUEST((uint32_t)v) && v <= 0xFFFFFFFFu)
        return app_g((uint32_t)v);
    return (uint8_t *)p;
}
static void store_be(uint8_t *t, unsigned long long v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--, v >>= 8)
        t[i] = (uint8_t)v;
}
static int is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

int __wrap_fn_80082928(const char *src, const char *fmt, ...)
{
    if (!src || !*src)
        return -1;
    va_list ap;
    va_start(ap, fmt);
    const char *in = src;
    int assigned = 0;
    for (const char *f = fmt; *f;) {
        if (is_space(*f)) {
            while (is_space(*f))
                f++;
            while (is_space(*in))
                in++;
            continue;
        }
        if (*f != '%' || f[1] == '%') {
            const char want = *f == '%' ? (f += 2, '%') : *f++;
            if (want == '%')
                while (is_space(*in))
                    in++;
            if (*in != want)
                break;
            in++;
            continue;
        }
        /* %[*][width][length]conversion */
        const char *s = f++;
        const int suppress = *f == '*' ? (f++, 1) : 0;
        while (*f >= '0' && *f <= '9')
            f++;
        int h = 0, l = 0;
        while (*f == 'h' || *f == 'l' || *f == 'L')
            *f == 'h' ? h++ : l++, f++;
        const char conv = *f;
        const char *set_end = f + 1;
        if (conv == '[') {   /* the scan set: ']' first is a member */
            set_end = f + 1;
            if (*set_end == '^')
                set_end++;
            if (*set_end == ']')
                set_end++;
            while (*set_end && *set_end != ']')
                set_end++;
            if (*set_end)
                set_end++;
        }
        f = set_end;
        char spec[288];
        int k = snprintf(spec, sizeof spec, "%.*s", (int)(f - s), s);
        if (conv == 'n') {
            if (!suppress)
                store_be(scan_target(va_arg(ap, void *)), (unsigned long long)(in - src), h >= 2 ? 1 : h ? 2 : l >= 2 ? 8 : 4);
            continue;
        }
        if (strchr("aAeEfFgG", conv))
            app_fail("sscanf: a float conversion (%s) has no native reader", spec);
        int used = -1;
        snprintf(spec + k, sizeof spec - (size_t)k, "%%n");
        if (strchr("dioxXu", conv)) {
            /* read at the widest, store at the length's width */
            char wide[300];
            const char *conv_at = s + 1 + suppress;
            while (*conv_at >= '0' && *conv_at <= '9')
                conv_at++;
            snprintf(wide, sizeof wide, "%%%s%.*sll%c%%n", suppress ? "*" : "", (int)(conv_at - (s + 1 + suppress)), s + 1 + suppress, conv);
            unsigned long long v = 0;
            if ((suppress ? sscanf(in, wide, &used) : sscanf(in, wide, &v, &used)) < (suppress ? 0 : 1) || used < 0)
                break;
            if (!suppress) {
                store_be(scan_target(va_arg(ap, void *)), v, h >= 2 ? 1 : h ? 2 : l >= 2 ? 8 : 4);
                assigned++;
            }
        } else if (conv == 'c' || conv == 's' || conv == '[') {
            if (suppress) {
                if (sscanf(in, spec, &used) < 0 || used < 0)
                    break;
            } else {
                uint8_t *t = scan_target(va_arg(ap, void *));
                if (sscanf(in, spec, (char *)t, &used) < 1 || used < 0)
                    break;
                assigned++;
            }
        } else {
            app_fail("sscanf: conversion %s has no native reader", spec);
        }
        in += used;
    }
    va_end(ap);
    return assigned;
}
