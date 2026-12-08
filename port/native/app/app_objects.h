/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* app_objects.h: object slots for the pictures between (app_objects.c) */
#ifndef APP_OBJECTS_H
#define APP_OBJECTS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APP_OBJECT_SLOTS 255  /* aurora_present.h AURORA_REDRAW_OBJECT_SLOTS: all the mark can name (an Aurora with fewer: gfx_object_slots) */
/* (the program's C units against its C++ ones on Windows: a C++ unit defines APP_PROGRAM_ABI before it includes this) */
#ifdef APP_PROGRAM_ABI
#define APP_OBJECTS_ABI APP_PROGRAM_ABI
#else
#define APP_OBJECTS_ABI
#endif
/* the rule's hook set (sim_rules_picture.c sim_object_slot), at the program's start */
APP_OBJECTS_ABI void app_objects_start(void);
/* the slots there are: the Aurora's (gfx_object_slots), at most APP_OBJECT_SLOTS; 0 without them or with APP_OBJECT_SLOTS=0 */
APP_OBJECTS_ABI int app_objects_on(void);
/* a draw site's object (the rule object_slot's hook, sim_rules_picture.c): its slot + 1 for this frame, 0 none (a thing
 * not moving, no room, a background race, off). `at`: the object in the race's memory; `part`: its kind in the low byte
 * (app_objects.c KINDS), the site's own word above */
APP_OBJECTS_ABI uint32_t app_objects_slot(uint32_t at, uint32_t part);
/* each slot's own move in the world (4x4, row-major, column vectors) `share` of the way from the frame drawn to the step
 * now in memory, never past it; the identity for one whose step was not its next. `first`: a request's first picture
 * (the end line's counts). Returns the slots in use */
APP_OBJECTS_ABI uint32_t app_objects_at(double share, int first, float out[APP_OBJECT_SLOTS][16]);
APP_OBJECTS_ABI void app_objects_say(void);   /* the run's end line */
#ifdef __cplusplus
}
#endif
#endif
