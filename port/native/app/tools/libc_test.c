/* libc_test.c: the game's sprintf (app_libc.c: __wrap_sprintf, app_game_vsnprintf) on the host's C library.
 *   clang -I port/native/app -I port/native/sim port/native/app/tools/libc_test.c port/native/app/app_libc.c -o T && T
 * 1. A text formatted onto itself, as the game makes every machine's file names (car.c fn_1_80294: sprintf(buf,
 *    "%s_0%d.gma", buf, i)): the name stays. glibc's snprintf gives "_03.gma" there, and with it no machine was drawn on
 *    Linux (2026-11-21); the first line printed says what this system's own snprintf does with it.
 * 2. Every %s form against the host's snprintf with a text of its own (no overlap): the same bytes and length, at every
 *    room from 0 up.
 * Prints "libc_test: PASS (N checks, 0 failed)" and exits 0, else each failure and 1.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_rt.h"

int __wrap_sprintf(char *dst, const char *fmt, ...);
int app_game_vsnprintf(char *dst, unsigned long cap, const char *fmt, va_list ap);

/* what app_libc.c links to: no arena here (no %s argument of this test is a guest address) */
__thread sim_arena *app_arena;
void app_fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    exit(2);
}

static int s_checks, s_failed;
static void check(int ok, const char *what, const char *got, const char *want)
{
    s_checks++;
    if (!ok) {
        s_failed++;
        printf("libc_test: FAIL %s: \"%s\", wanted \"%s\"\n", what, got, want);
    }
}

static int game_n(char *dst, unsigned long cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = app_game_vsnprintf(dst, cap, fmt, ap);
    va_end(ap);
    return n;
}
static int host_n(char *dst, size_t cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(dst, cap, fmt, ap);
    va_end(ap);
    return n;
}

int main(void)
{
    /* the host's own snprintf with a text onto itself (through a pointer: no compiler's knowledge of the call) */
    {
        char b[64] = "wildgoose";
        int (*volatile host)(char *, size_t, const char *, ...) = snprintf;
        host(b, sizeof b, "%s.tpl", b);
        printf("libc_test: this system's snprintf formats a text onto itself as \"%s\"\n", b);
    }
    /* 1. onto itself */
    static const struct { const char *fmt; int n; const char *want; } own[] = {
        {"%s.tpl", 0, "wildgoose.tpl"},       {"%s.gma", 0, "wildgoose.gma"},     {"%s_0%d.gma", 3, "wildgoose_03.gma"},
        {"%s_sv%d.tpl", 0, "wildgoose_sv0.tpl"}, {"%s_cv%d.tpl", 2, "wildgoose_cv2.tpl"}, {"%s_crash.gma", 0, "wildgoose_crash.gma"},
        {"%s", 0, "wildgoose"},               {"%12s|", 0, "   wildgoose|"},      {"%-12s|", 0, "wildgoose   |"},
        {"%.4s%d", 7, "wild7"},
    };
    for (size_t i = 0; i < sizeof own / sizeof own[0]; i++) {
        char b[64] = "wildgoose", c[64] = "wildgoose";
        const int n = __wrap_sprintf(b, own[i].fmt, b, own[i].n);
        check(!strcmp(b, own[i].want) && n == (int)strlen(own[i].want), own[i].fmt, b, own[i].want);
        const int m = game_n(c, sizeof c, own[i].fmt, c, own[i].n);
        check(!strcmp(c, own[i].want) && m == (int)strlen(own[i].want), own[i].fmt, c, own[i].want);
    }
    /* 2. the forms, against the host's */
    static const char *const forms[] = {"%s", "[%s]", "%10s|", "%-10s|", "%.3s|", "%10.3s|", "%-10.3s|", "%.0s|", "%2s|",
                                        "%s and %d", "%d and %s", "%s%s"};
    static const char *const texts[] = {"", "a", "wildgoose", "a longer text than the widths"};
    for (size_t f = 0; f < sizeof forms / sizeof forms[0]; f++)
        for (size_t t = 0; t < sizeof texts / sizeof texts[0]; t++)
            for (size_t cap = 0; cap <= 48; cap += cap < 4 ? 1 : 11) {
                char a[64], b[64];
                memset(a, '#', sizeof a), memset(b, '#', sizeof b);
                int n, m;
                if (!strcmp(forms[f], "%d and %s"))
                    n = game_n(a, cap, forms[f], 42, texts[t]), m = host_n(b, cap, forms[f], 42, texts[t]);
                else if (!strcmp(forms[f], "%s%s"))
                    n = game_n(a, cap, forms[f], texts[t], texts[t]), m = host_n(b, cap, forms[f], texts[t], texts[t]);
                else
                    n = game_n(a, cap, forms[f], texts[t], 42), m = host_n(b, cap, forms[f], texts[t], 42);
                a[63] = b[63] = 0;
                check(n == m && !memcmp(a, b, 63), forms[f], cap ? a : "(room 0)", cap ? b : "(room 0)");
            }
    /* the stars */
    static const struct { const char *fmt; int w, p; } stars[] = {
        {"%*s|", 12, 0}, {"%*s|", -12, 0}, {"%-*s|", 12, 0}, {"%.*s|", 4, 0}, {"%.*s|", -1, 0}, {"%*.*s|", 12, 4}, {"%*.*s|", -12, 4},
    };
    for (size_t i = 0; i < sizeof stars / sizeof stars[0]; i++) {
        char a[64], b[64];
        const int two = strstr(stars[i].fmt, "*.*") != 0;
        const int n = two ? game_n(a, sizeof a, stars[i].fmt, stars[i].w, stars[i].p, "wildgoose")
                          : game_n(a, sizeof a, stars[i].fmt, stars[i].w, "wildgoose");
        const int m = two ? host_n(b, sizeof b, stars[i].fmt, stars[i].w, stars[i].p, "wildgoose")
                          : host_n(b, sizeof b, stars[i].fmt, stars[i].w, "wildgoose");
        check(n == m && !strcmp(a, b), stars[i].fmt, a, b);
    }
    printf("libc_test: %s (%d checks, %d failed)\n", s_failed ? "FAIL" : "PASS", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
