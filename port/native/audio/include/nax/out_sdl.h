/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
/* The mixer's frames to the player's speakers through SDL3. The host hands over each frame the OUTPUT command made
 * (nax_output: 160 stereo samples at 32 kHz, every 5 ms of game time: the AI's DMA interrupt on the console) and keeps
 * a few frames queued; SDL converts to the device's rate. One stream, no callback: the caller paces itself with
 * nax_sdl_queued. */
#ifndef NAX_OUT_SDL_H
#define NAX_OUT_SDL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nax_sdl nax_sdl;

/* Opens the default playback device for 16-bit stereo at `rate` (NAX_RATE, or the console's AI rate 32028 for
 * Dolphin's pitch); NULL with SDL's error in nax_sdl_error() when there is no device. SDL's audio subsystem is
 * initialised (and left to the caller's SDL_Quit). `volume` 0..1 (0: muted, as a muted game is). */
nax_sdl* nax_sdl_open(int rate, float volume);
const char* nax_sdl_error(void);
/* Queues frames (interleaved left, right, host order). 0 on an SDL error. */
int nax_sdl_push(nax_sdl* s, const int16_t* lr, int frames);
/* Frames queued and not yet played. */
int nax_sdl_queued(nax_sdl* s);
void nax_sdl_set_volume(nax_sdl* s, float volume);
/* Blocks until the queue holds at most `frames` frames (the caller's pacing when it is not paced by video). */
void nax_sdl_wait(nax_sdl* s, int frames);
void nax_sdl_close(nax_sdl* s);

#ifdef __cplusplus
}
#endif

#endif
