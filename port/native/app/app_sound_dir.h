/* app_sound_dir.h: where each of the game's voices comes from (surround-1; app_sound_dir.c). The game works out the
 * direction of every placed sound from its camera and folds it into a stereo pan; this joins each AX voice back to
 * the source it was placed from, so the renderer can place it around the listener. Read only: the game's memory is
 * read, and the site rows that call in here write only this file's (per-race, thread-local) state.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_SOUND_DIR_H
#define APP_SOUND_DIR_H
#include <stdint.h>
#include "nax/render.h"

/* each list (the game's thread, the race being heard): the direction of every voice of the record `l` (its
 * placed/az/el/dist fields); placeless voices get placed 0 */
void snd_dir_fill(nax_rnd_list *l);
/* the run's counts for the log at the end */
void snd_dir_end_say(void);
/* (APP_SOUND_LOG or a spatial audio test) a line about the placed voices now, at most once a second */
void snd_dir_say(void);
#endif
