/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* app_flat.h: flat parts in the pictures between (app_flat.c) */
#ifndef APP_FLAT_H
#define APP_FLAT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APP_FLAT_SLOTS 64  /* aurora_present.h AURORA_REDRAW_FLAT_SLOTS */
/* (the program's C units against its C++ ones on Windows: a C++ unit defines APP_PROGRAM_ABI before it includes this) */
#ifdef APP_PROGRAM_ABI
#define APP_FLAT_ABI APP_PROGRAM_ABI
#else
#define APP_FLAT_ABI
#endif
/* the rules' hook set (sim_rules_picture.c sim_flat_hook), at the program's start */
APP_FLAT_ABI void app_flat_start(void);
/* 1 with an Aurora that has flat slots (and not APP_FLAT_PARTS=0) */
APP_FLAT_ABI int app_flat_on(void);
/* each slot's whole correction (4x4, row-major, column vectors, in the space the packets are placed in) `share` of the way
 * from the frame drawn to the next true one; the identity for a part whose count is not the one its call ahead was made
 * for. `first`: a request's first picture (the end line's counts). Returns the slots in use (0: none this frame) */
APP_FLAT_ABI uint32_t app_flat_at(double share, int first, float out[APP_FLAT_SLOTS][16]);
APP_FLAT_ABI void app_flat_say(void);   /* the run's end line */
/* the slots this frame's parts hold (app_tags.c: the name tags hold theirs at the top, given before these: app_tags_slots_held) */
APP_FLAT_ABI uint32_t app_flat_slots_now(void);
#ifdef __cplusplus
}
#endif
#endif
