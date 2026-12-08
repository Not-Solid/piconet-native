/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* ppc_mtx_check.h: the test switch of ppc_mtx.c's fast paths (its section "the fast paths") and the check's counts.
 * The embedder may set ppc_mtx_mode before the sim runs; nothing of a race depends on it (every mode stores the same
 * bytes). Defined by the plain copy of ppc_mtx.c only. */
#ifndef PPC_MTX_CHECK_H
#define PPC_MTX_CHECK_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* 0: the fast paths, the old code where one does not apply (every build's default);
 * 1: the check: each call with a fast path runs both ways from the same memory and compares all they wrote;
 * 2: the old code only (tests, measurements). */
extern int ppc_mtx_mode;
/* 1 when this build has the fast paths (x86-64 with AVX2 and FMA); else every mode is the old code */
extern const int ppc_mtx_fast;
/* the check's counts by group: calls, fast path taken, sent to the old code, DIFFERING */
#define PPC_MTX_GROUPS 12
#define PPC_MTX_GROUP_NAMES                                                                                           \
    "mtxA x vector", "into mtxA's frame", "translate", "rotate", "product", "set", "scale", "rigid inverse", "copy",  \
        "3x3 to mtxA", "from quaternion", "unit columns"
extern uint64_t ppc_mtx_check_n[PPC_MTX_GROUPS][4];
#ifdef __cplusplus
}
#endif
#endif
