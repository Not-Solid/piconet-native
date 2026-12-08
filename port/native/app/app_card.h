/* app_card.h: the ghost store over the memory card of app_card.c (README.md "Time Attack", "The ghost store").
 * The store is the Ghosts folder (APP_PATH_GHOSTS): every ghost is the exact .gci the game's card writer makes (memcard.c
 * fn_1_C062C, kind 2: the 0x40-byte entry and 0x6000 bytes), so files from Dolphin or a console load as they are and an
 * export is the file itself. The auto-saved best of each course is kept in its Best subfolder (one per course); every
 * other file (the game's Save Ghost, files dropped in) is never removed or replaced by the program.
 * The game's card sees a view of the store, never the folder: only what the Time Attack asks for (its course's ghosts,
 * the fastest first, at most APP_CARD_VIEW_MAX), and otherwise no ghost file at all, so a save always has room and
 * never offers to overwrite or delete a stored ghost.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_CARD_H
#define APP_CARD_H
#include <stddef.h>
#include <stdint.h>

#define APP_CARD_VIEW_MAX 8           /* the course's ghosts the game's list holds at most (its list has 127 places) */
#define APP_CARD_BEST_FOLDER "Best"   /* the auto-saved bests, under the Ghosts folder */

/* one ghost of the store (the page's list) */
typedef struct app_card_ghost {
    uint32_t time;        /* min << 20 | sec << 12 | ms, as a record's */
    int automatic;        /* 1: the course's auto-saved best (in the Best folder) */
    char file[260];       /* its place under the Ghosts folder ("8P-GFZE-....gci" or "Best/8P-GFZE-....gci") */
} app_card_ghost;

/* the page's list (the game thread): the course's ghosts, fastest first, at most max into out;
 * the folder is read on a thread of its own (again: read again now, the page opened). -1 while the first read runs */
int app_card_ghosts(uint32_t course, app_card_ghost *out, int max, int again);

/* Time Attack's set-up (the game thread, at its load): the store read now for the course; the game's card shows the
 * course's ghosts from the next mount on (the wanted file first when given, then the fastest), until
 * app_card_ghost_view_end. Returns the course's fastest ghost in milliseconds (0: none) */
uint32_t app_card_ghost_view(int course, const char *wanted);
void app_card_ghost_view_end(void);
/* the wanted file's 0x28-byte ghost header when the view holds it (NULL: not in the view) */
const uint8_t *app_card_ghost_view_wanted(void);
/* the course's fastest stored ghost now, in milliseconds (0: none): the view's read, and every ghost written since */
uint32_t app_card_store_best(int course);
/* the next ghost file the game's card writer makes is the course's auto-saved best (-1: none): it goes to the Best
 * folder and, once written, the course's earlier auto-saved best is removed */
void app_card_ghost_auto(int course);
/* the store file the game's card wrote last ("" none yet) */
const char *app_card_ghost_last(void);

/* the store's FILE written byte for byte to PATH (a .gci Dolphin and a console import): 0, or -1 with plain words in why */
int app_card_ghost_export(const char *file, const char *path, char *why, size_t n);

#endif
