/* ctx_check.c: sim_ctx_make / sim_ctx_switch on this host (L-ARM.5: the AArch64 switch is new; x86-64 is checked the
 * same way). Two contexts and the main one hand control round 100,000 times; each keeps values in callee-saved
 * integer and float registers across the switches (the compiler puts a value live across a call there) and checks
 * them, and the stacks' alignment at entry. Built and run by sim/tests/ctx_check.sh. Exit 1 on a difference.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "sim_inst.h"

/* what sim_arena.c's other parts would link (this test reaches none of them) */
void sim_os_stack_bounds(sim_ctx *from, sim_ctx *to) { (void)from, (void)to; }

#define ROUNDS 100000
static sim_ctx s_main, s_a, s_b;
static int s_bad;
static volatile int s_turns;

static __attribute__((noinline)) double work(double x, int k) { return x * 1.0000001 + (double)k; }

static void body(void *arg)
{
    const intptr_t me = (intptr_t)arg;
    if (((uintptr_t)__builtin_frame_address(0) & 15) != 0)
        s_bad++, printf("context %ld: frame not 16-byte aligned\n", (long)me);
    double f0 = 1.5 * (double)me, f1 = -3.25, f2 = 1e10, f3 = 0.125 * (double)me;
    long i0 = me * 11, i1 = me * 13, i2 = me * 17;
    for (int r = 0;; r++) {
        f0 = work(f0, r), f1 = work(f1, r), i0 += r, i1 ^= r, i2 -= r;
        const double e0 = f0, e1 = f1, e2 = f2, e3 = f3;
        const long j0 = i0, j1 = i1, j2 = i2;
        s_turns++;
        sim_ctx_switch(me == 1 ? &s_a : &s_b, me == 1 ? &s_b : &s_main);
        if (e0 != f0 || e1 != f1 || e2 != f2 || e3 != f3 || j0 != i0 || j1 != i1 || j2 != i2) {
            s_bad++;
            printf("context %ld round %d: a callee-saved value changed across the switch\n", (long)me, r);
        }
    }
}

int main(void)
{
    static uint8_t stack_a[1 << 16] __attribute__((aligned(16))), stack_b[1 << 16] __attribute__((aligned(16)));
    sim_ctx_make(&s_a, stack_a, stack_a + sizeof stack_a, body, (void *)1);
    sim_ctx_make(&s_b, stack_b, stack_b + sizeof stack_b, body, (void *)2);
    double g = 2.75;
    long h = 12345;
    for (int r = 0; r < ROUNDS; r++) {
        const double was = g;
        const long hw = h;
        sim_ctx_switch(&s_main, &s_a);
        if (g != was || h != hw)
            s_bad++, printf("main round %d: a callee-saved value changed\n", r);
        g = work(g, r), h += r;
    }
    printf("ctx_check: %d rounds, %d switches, %d differences\n", ROUNDS, s_turns, s_bad);
    return s_bad || s_turns != 2 * ROUNDS ? 1 : 0;
}
