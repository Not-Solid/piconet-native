/* app_mods.h: the player's mods (Create's Mods page, menu/menu_create.h; the launcher's Mods section, 0.6.5): the Mods
 * folder (app_paths.h APP_PATH_MODS) read, switched, ordered and imported into through port/native/mods (the launcher's
 * mod library in C++: the same folder, manifests and list, so a launcher's Mods folder is this program's), and the
 * files the mods that are on lay over the disc's at this start (app_disc_overlay; app_create.c lays them).
 *
 * The overlay is the start's: the files of the mods on when the program started, in the list's order (a mod higher on
 * the page over a lower one's). Which of their files depends on the process (owner 2026-11-03, 11-20):
 *   - Piconet's own (the menu, Practice, online): the guarded set, as a race may use them (the import's guard: every
 *     look file; a car data or course file only with the disc's race fields: fzgx/mod_files.h's rules for a start that
 *     is not the offline game);
 *   - Classic's (app_original.h app_original_on, the game as it shipped: single player): the offline set, every data
 *     file of the mods that are on, the cards' "Single player" files (a changed course, track model, car data, a
 *     ghost) among them.
 * Code (sys/, main.dol, a .rel, enemy_line/) is never laid in either. A switch, a move, an import or a remove is from
 * the next start, and the view says so (`restart`). Classic is a start of its own, so it reads the list as it stands
 * when it starts (app_mods_settle has the menu's last change written first).
 *
 * Threads: the folder's reads and writes, the imports and the pictures' decoding run on a worker thread of this unit's;
 * the list the menu reads is the main thread's, changed by the acts at once and by a finished job at app_mods_frame.
 * A C++ host unit (README-windows.md "Calls"): the menu's hooks reach it through app_create.c's C functions.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_MODS_H
#define APP_MODS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct menu_mods_view;   /* menu/menu_create.h */
struct menu_tree_view;

/* Once, at the start, before the game boots (the start's thread): the Mods folder ("" or NULL none) read and the
 * start's overlay made: the offline set when `offline` (Classic's process), else the guarded set. Nothing is written. */
void app_mods_open(const char *folder, int offline);
/* The start's overlay: file i's path on the disc under files/ ('/' between names), the mod's file that holds its bytes
 * and its length; the later of two for one path is the one to take. 0 out of range. */
int app_mods_overlay_count(void);
int app_mods_overlay_get(int i, const char **disc, const char **host, uint32_t *size);

/* 1 when this start's overlay lays a file of the stock machine whose files are named `name` (the game's own name for
 * them: vehicle/NAME_e.arc.lz, vehicle/NAME_p.arc.lz, anything under vehicle/NAME/): the Garage's MODS shelf. A file
 * the disc does not have is not counted. Main thread. */
int app_mods_machine(const char *name);
/* The program ends (the main page's CLASSIC starts it again as Classic): the list's last change written first, waited
 * for at most `ms` milliseconds (an import under way is not waited for). Main thread. */
void app_mods_settle(int ms);

/* Once a frame (main thread): finished jobs taken; 1 when the view changed */
int app_mods_frame(void);
void app_mods_view(struct menu_mods_view *out);
/* menu_create.h's acts but the dialogs (app_create.c opens those and passes the path as MC_ADD_PATH) */
void app_mods_act(int act, const char *id, const char *text);
const uint8_t *app_mods_picture(const char *id);
/* a mod's tree as it shows (menu_create.h menu_mods_tree; `id` "": the chooser's) */
void app_mods_tree(const char *id, struct menu_tree_view *out);

#ifdef __cplusplus
}
#endif
#endif
