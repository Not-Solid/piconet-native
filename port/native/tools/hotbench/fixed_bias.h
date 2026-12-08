/* fixed_bias.h: form (b) of the hot-function bench (README.md here), force-included (-include) into every unit of the
 * tree and of stage 1 (port/native/ppc) in the bench's own build only. The memory rule as the game has it (byte order,
 * 32-bit guest pointers, the low-page tests), but the arena's base is a constant the compiler knows instead of the
 * running thread's `__thread ppc_mem_bias`, reloaded after every call. hotbench_sim_mem.h is sim_mem.h with that one
 * declaration replaced (build.sh writes it with sed; the same include guard, so sim_mem.h itself is then skipped). The
 * bench places its one arena there (main.c wraps the reserve). HOTBENCH_NO_LOW_TESTS also drops the low-page tests (form
 * b2: exact only on an input where form (a) never took one; main.c counts them). Never part of the game's build.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef HOTBENCH_FIXED_BIAS_H
#define HOTBENCH_FIXED_BIAS_H
#include <stdint.h>
#define HOTBENCH_BIAS 0x100000000000ull
#define ppc_mem_bias ((uint8_t *)(uintptr_t)HOTBENCH_BIAS)
#include "hotbench_sim_mem.h"
#ifdef HOTBENCH_NO_LOW_TESTS
#undef SIM_NZ
#undef SIM_NZW
#define SIM_NZ(p) (p)
#define SIM_NZW(p) (p)
#endif
#endif
