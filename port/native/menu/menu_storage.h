/* menu_storage.h: Options' STORAGE page's rows (menu_storage.c; app/README.md "Where files are kept"), over the one
 * path API (app/app_paths.h) and the settings' storage keys (app_core.h app_storage).
 *
 * The rows: Game disc, Layout (which layout runs, app_paths.h: Installed, Portable or Data folder; shown only), Your
 * files (the user files' root), Replays and, in a portable copy, File types (whether .fzrp and .fzmode open in this
 * copy: its hooks write none, so A is the player's way to them, app_install.h); with Advanced on (settings.json "storageAdvanced",
 * off by default: app_menu.c's toggle) also each other kind's folder (Ghosts .. Saves), Graphics cache and the program's
 * own folder (settings, logs: shown, not moved). A folder chosen for a hidden row still applies; Your files' line then
 * says "Some kinds are kept elsewhere: Advanced." (owner 2026-11-16: "Storage has too many options"). A path row (menu.h MENU_OPT_PATH): A types a path (the
 * keyboard, or the pads' on-screen keyboard), X Browse... (the system's folder dialog; the disc's: a file dialog), Y back
 * to the default. A folder changed while the old one holds files asks "MOVE ...?" (menu_confirm.h): YES copies every
 * file, checks it, then removes the old (app_paths.h app_move_start: never through a link); NO leaves them where they
 * are and new files go to the new folder. The disc and the cache apply at the next start (the cache moved then).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef MENU_STORAGE_H
#define MENU_STORAGE_H
#include "menu.h"

int mst_is_item(int item);                         /* one of the STORAGE page's items */
int mst_look(int item, menu_opt_look *out);        /* 0: as out says */
void mst_text(int item, const char *utf8);         /* a path typed in (Enter) */
void mst_browse(int item);                         /* X */
void mst_default(int item);                        /* Y */
void mst_open(int item);                           /* A on the program's folder: shown in the system's file browser;
                                                    * on File types: this copy's (app_install_types_claim) */
const char *mst_ok_word(int item);                 /* A's word on the control line ("Open", "Set"), NULL none */
/* each frame while Options shows: the dialog's answer, the question's, the move's progress */
void mst_update(double now);

#endif
