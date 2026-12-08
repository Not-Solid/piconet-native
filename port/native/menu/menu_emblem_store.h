/* menu_emblem_store.h: where the player's emblems are kept (README.md "Emblems: the station").
 *
 * - Each machine's four emblems (menu_emblem.h emblem_set): garage-emblems.bin beside garage-builds.json. A stock
 *   machine keeps its own set; a custom build its own, named by its three parts (the placement is the parts' own: the
 *   part boxes come by part id), so the racer's custom in settings.json finds its set without a field of its own.
 * - Emblem files (the game's .gci, "fze" kind 4) the player made or brought: the emblem folder, today DATA/emblem/.
 *   estore_emblem_dir is the one place that names it (the user-data folder layout replaces it there).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_EMBLEM_STORE_H
#define MENU_EMBLEM_STORE_H
#include <stddef.h>
#include <stdint.h>
#include "menu_emblem.h"
#ifdef __cplusplus
extern "C" {
#endif

struct garage_build;
#define ESTORE_KEY 32
/* the key of a build's set: "stock N" or "parts B C K" */
void estore_key(const struct garage_build *b, char out[ESTORE_KEY]);
void estore_key_stock(int machine, char out[ESTORE_KEY]);
void estore_key_parts(int body, int cockpit, int booster, char out[ESTORE_KEY]);
/* the set kept for `key`: 1 and *out, or 0 (out cleared) when none is kept */
int estore_get(const char *key, emblem_set *out);
/* kept (an empty set forgets the key) and the file written at once; 0, or -1 when it cannot be written */
int estore_put(const char *key, const emblem_set *set);
/* a count that moves at every change kept (a page's picture of a set made again) */
uint32_t estore_changes(void);
/* the store's file (tests: ESTORE_FILE; else garage-emblems.bin beside the builds' file) */
void estore_path(char *out, size_t n);

/* the player's racer's emblems (settings.json "racer": its stock machine's kept set, or its custom's by its three
 * parts; none kept, a stock machine wears the player's emblem file from before the station on slot 1) into *set (cleared
 * first); the used slots. What a race's seat of the player wears, and what the lobby link tells the others */
int emblem_racer_set(emblem_set *set);
/* a build's emblems as emblem_racer_set finds the racer's (its kept set; a stock machine with none the emblem file
 * from before the station); the used slots */
int emblem_build_set(const struct garage_build *b, emblem_set *set);
/* a race's seat given them (emblem_racer_set) and taken as the player's own (emblem_race_own); 1 when it wears any */
int emblem_race_player(int seat);
/* the emblem folder (made when missing); 0, or -1 when there is no data folder */
int estore_emblem_dir(char *out, size_t n);
/* a picture saved as a new emblem file there ("emblem-YYYYMMDD-HHMMSS[-n].gci"); 0 and its path, or -1 */
int estore_emblem_save(const uint8_t pic[EMBLEM_BYTES], char *path, size_t n);
/* a picture saved over the emblem file `name` (MY EMBLEMS' name: the file's, without .gci) in the folder; 0, or -1 */
int estore_emblem_save_over(const uint8_t pic[EMBLEM_BYTES], const char *name);
/* the game's emblem save file (the card's entry, the save with its checksum: tools/emblem_gci.py's) of a picture */
#define EMBLEM_GCI_BYTES (0x40 + 0x6000)
void emblem_gci_make(const uint8_t pic[EMBLEM_BYTES], uint32_t now, uint8_t out[EMBLEM_GCI_BYTES]);
/* ... with the card's second comment line `comment` (32 characters at most; "EMBLEM" in emblem_gci_make) */
void emblem_gci_make_named(const uint8_t pic[EMBLEM_BYTES], uint32_t now, const char *comment,
                           uint8_t out[EMBLEM_GCI_BYTES]);
/* MY EMBLEMS' files by name (the file's, without .gci), emblem-flow step 10:
 *   estore_emblem_path:   its path; 0, or -1 (no folder, a bad name)
 *   estore_emblem_name:   `typed` made a file name (the characters Windows refuses as '-', trimmed, 40 at most); 0,
 *                         or -1 when nothing is left
 *   estore_emblem_rename: the file renamed `to` (estore_emblem_name's), its card comment the new name; 0, -1 failed,
 *                         -2 a file of that name is there already
 *   estore_emblem_copy:   a copy beside it ("NAME copy", "NAME copy 2", ...): 0 and the copy's name in `made`, or -1
 *   estore_emblem_delete: the file deleted; 0, or -1 */
int estore_emblem_path(const char *name, char *out, size_t n);
int estore_emblem_name(const char *typed, char *out, size_t n);
int estore_emblem_rename(const char *name, const char *to);
int estore_emblem_copy(const char *name, char *made, size_t n);
int estore_emblem_delete(const char *name);
/* a picture saved as a new file named `name` (estore_emblem_name's; "NAME 2", "NAME 3" ... when taken), its card comment
 * the name: 0 and the name used in `made`, or -1 */
int estore_emblem_save_as(const uint8_t pic[EMBLEM_BYTES], const char *name, char *made, size_t n);

/* ---- the avatar: the emblem shown beside the player's name (Options' ONLINE "Avatar", settings.json "avatar", README.md
 * "Avatars"). The setting: "" Machine emblem (the default: the raced build's first emblem, as emblem_racer_set finds
 * it; none there, no avatar), "none", or a picture's name (64 lowercase hex, menu_emblem_shelf.h eshelf_pic_name) found
 * on the shelves (a picture no longer there: Machine emblem, the setting kept). ---- */
enum { EMBLEM_AVATAR_MACHINE, EMBLEM_AVATAR_NONE, EMBLEM_AVATAR_PICTURE };
/* the setting as kept ("" none kept: Machine emblem) */
const char *emblem_avatar_setting(void);
/* the avatar now: its kind as shown (EMBLEM_AVATAR_*), its picture's name (hex, "" no picture) and bytes, and the
 * picture's name on its shelf (`name`, n: may be NULL) */
int emblem_avatar(char hex[65], uint8_t pic[EMBLEM_BYTES], char *name, size_t n);
/* a new setting ("" Machine emblem, "none", a picture's name): kept (menu.h menu_option_text, MENU_OPT_AVATAR) */
void emblem_avatar_choose(const char *value);
/* each menu frame (app_menu.c): the link told the avatar (menu_online.h menu_online_avatar_set) at the first frame and
 * at each change (the setting, the raced build, its emblems, the shelves) */
void emblem_avatar_frame(void);

#ifdef __cplusplus
}
#endif
#endif
