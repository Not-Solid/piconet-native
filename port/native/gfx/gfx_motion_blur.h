/* gfx_motion_blur.h: Motion Blur Shutter's steps and its default, the one place they are written (gfx.h includes it; so does
 * app_core.cpp, which reads settings.json and cannot include gfx.h: the program's C functions have another calling
 * convention there). Numbers only.
 *
 * GFX_MOTION_BLUR_SHUTTER_DEFAULT is THE default strength of the game's one motion blur (menus and races alike): the
 * shutter time in milliseconds a new player starts with. The owner chose 4 ms on 2026-11-16 ("It can be adjusted later
 * if needed"): change this one number to change it everywhere (the settings' default, the Options row, the renderer's
 * start). It must be one of GFX_MOTION_BLUR_SHUTTERS.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef GFX_MOTION_BLUR_H
#define GFX_MOTION_BLUR_H
/* GFX_MOTION_BLUR_DEFAULT: Motion Blur for a player who never set it (settings.json without "motionBlur"). OFF since
 * 2026-11-22 (owner: "Motion blur should be off by default period."; the advanced features are the player's to set);
 * `AURORA_MBLUR=1` in the environment turns it on whatever the settings say (tests: gfx_frame.c gfx_motion_blur_forced).
 * Before: on again
 * since 2026-11-17: it was off for a day (2026-11-16) while on made Aurora draw nearly every scene draw twice (the game's
 * destination alpha needs dual-source blending, which WebGPU allows with one colour target only, and the blur's motion
 * target is a second). Aurora's alpha marks (GXRuntime lib/gx/pipeline.hpp) took the second draw away; gfx/README.md
 * "Motion blur" has the numbers. */
#define GFX_MOTION_BLUR_DEFAULT 0
#define GFX_MOTION_BLUR_SHUTTERS {1, 2, 3, 4, 6, 8, 12, 16, 24, 33}
#define GFX_MOTION_BLUR_SHUTTER_COUNT 10
#define GFX_MOTION_BLUR_SHUTTER_DEFAULT 4
#endif
