/* app_presets.h: the presets' store (menu/menu_presets.h "the presets' store and the pages' bodies"; app/README.md
 * "Presets"): a named set of a page's settings, one small file each in the user files' Presets folder (app_paths.h
 * APP_PATH_PRESETS), a folder per page (Lobby, Practice), NAME.fzpreset:
 *   {"piconetPreset":1,"page":"lobby"|"practice","name":"Friday Knockout","body":{...}}
 * The body is the page's own text, kept byte for byte (two equal sets of settings are equal strings). The name shown is
 * the file's inner name (a file someone shared shows under it; none: the file's stem); the file's name is the name
 * made safe for Windows. Two names that differ only by case are one preset.
 *
 * Threads: the folder's reading and every write and delete run on a worker of the store's own, never in a frame (as
 * app_modes.h's scan). The list the pages read changes between frames (app_presets_frame: a finished scan taken) and
 * at once on a save or a delete (the file follows on the worker); app_presets_rev moves on with each change.
 * Limits: a file over 64 KB, or not that object, or of the other page, is skipped (one log line); a body of
 * APP_PRESET_BODY_MAX bytes or more is refused; 255 presets a page (by name: the rest not listed, one log line); a name
 * is 1..32 characters (UTF-16 units) once trimmed, and 95 bytes of UTF-8 at most.
 * The log: "presets: ..." for each scan (its count), save and delete.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PRESETS_H
#define APP_PRESETS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { APP_PRESETS_LOBBY, APP_PRESETS_PRACTICE, APP_PRESETS_PAGES };   /* menu_presets.h MENU_PRESETS_* */
#define APP_PRESET_BODY_MAX 8192   /* menu_presets.h MENU_PRESET_BODY_MAX: a body with its 0 */
#define APP_PRESETS_MOST 255       /* a page's presets (menu_presets.h MPS_MAX less Default) */
#define APP_PRESET_NAME_UNITS 32   /* menu_presets.h MPS_NAME_MAX */

/* The Presets folder (app_paths.h APP_PATH_PRESETS: the system's narrow path), before the first scan; NULL or "": no
 * folder (the lists stay empty, a save is refused). The pages' folders are made at their first write. Called again with
 * another folder (Options > Storage moved it: menu_storage.c folders_again): the lists are emptied and both pages read
 * again from the new one (a scan of the old one under way is dropped); the same folder again: nothing. */
void app_presets_open(const char *folder);
/* the page's folder read again on the worker (the page opened); a scan of that page under way is let finish */
void app_presets_scan(int page);
/* Once a frame (main thread): finished scans taken; 1 when a page's list changed this frame */
int app_presets_frame(void);
/* the worker's jobs all done (tests) */
int app_presets_idle(void);

uint32_t app_presets_rev(int page);
int app_presets_count(int page);
typedef struct app_preset_view {
    const char *name;              /* as shown */
    const char *mode;              /* the body's "mode" ("" none) */
    const char *mode_file;         /* ... "modeFile" ("" none) */
    const char *mode_hash;         /* ... "modeHash" ("" none) */
    const char *body;              /* the body; these texts are the store's own until the next frame */
    const char *file;              /* the file's whole path (UTF-8) */
} app_preset_view;
int app_presets_get(int page, int i, app_preset_view *out);   /* 1, 0 none */
/* `body` under `name` (trimmed; the same name whatever its case: that preset replaced, under the new spelling, in the
 * same file); the list has it at once, the file is written on the worker. 0: not a name a file can have (empty, too
 * long, nothing left once made safe), a body that is not one JSON object or is too long, the store full, or no folder */
int app_presets_save(int page, const char *name, const char *body);
/* preset i's file deleted on the worker (exactly that file, by its path, with C's remove; never a folder), the list
 * without it at once */
void app_presets_remove(int page, int i);

/* the file name a preset's name is saved under (no folder, ".fzpreset" added): the characters a Windows file name
 * cannot have as '_', trailing dots and spaces dropped, a reserved device name (CON, PRN, AUX, NUL, COM1..9, LPT1..9)
 * with '_' after it; "" when nothing is left */
int app_presets_file_name(const char *name, char *out, int bytes);

#ifdef __cplusplus
}
#endif
#endif
