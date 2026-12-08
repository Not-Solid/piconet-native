/* app_balance.h: the stat packs the program has (Create's Balance page, menu/README.md "Create"): the built-in packs
 * (the protocol's own pack files: GX Unleashed, F-Zero GX+; gen/app_modes.g.h by app/gen_modes.py), Stock (the disc's
 * own stats, no pack) and the player's own (every .fzstats file in the Balance folder, app_paths.h APP_PATH_BALANCE),
 * each read by the core's reader of a pack file (fzgx/stat_pack_text.h). The ONE list of stat packs: Practice's modes
 * name a pack out of it (app_modes.cpp), the main page's stat pack setting takes its values from it, the Balance page
 * shows it.
 *
 * Threads: the built-ins are read at app_balance_open; the Balance folder is read on a worker thread of this unit's
 * (app_balance_scan) and its list swapped in at app_balance_frame on the main thread, so a page never waits on a file
 * and the list never changes inside a frame. count/get/find are the main thread's.
 * Every text a view gives stays at its address for the program's life (a race's set-up keeps stats_json across
 * frames), also after its file left the list.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_BALANCE_H
#define APP_BALANCE_H
#ifdef __cplusplus
extern "C" {
#endif

enum { APP_BALANCE_STOCK, APP_BALANCE_BUILT_IN, APP_BALANCE_YOURS };
#define APP_BALANCE_DEFAULT "GX Unleashed"   /* what is played online: where a player starts */

typedef struct app_balance_view {
    int group;                /* APP_BALANCE_* */
    const char *name;         /* "GX Unleashed", "F-Zero GX+", "Stock", a file's pack's name */
    const char *author;       /* "" none */
    const char *version;      /* the file's "version" line ("5", "5.0.4": every pack file has one); "" for Stock. Shown,
                               * never part of what names the pack: one name, one pack, whatever its version */
    const char *label;        /* the name as a page shows it, with the version: "GX Unleashed v5"; "Stock" */
    const char *fingerprint;  /* 40 hex digits; "" for Stock */
    const char *stats_json;   /* the pack as a match start carries one (setup.stats: name, fingerprint, values); NULL for
                               * Stock: the disc's stats */
    const char *file;         /* a player's file's name in the Balance folder; "" otherwise */
    int values;               /* how many values the pack changes (0 for Stock) */
} app_balance_view;

/* The Balance folder (app_paths.h APP_PATH_BALANCE; NULL or "": none, no packs of the player's) and the built-ins read,
 * once at the start. */
void app_balance_open(const char *folder);
const char *app_balance_folder(void);
/* Read the Balance folder again, on the worker; never waits. */
void app_balance_scan(void);
/* Once a frame (main thread): a finished scan's list taken; 1 when the list changed this frame */
int app_balance_frame(void);

/* The list: GX Unleashed, the other built-ins by name, Stock, then the player's by name. A player's file whose pack
 * has the name of one before it in the list is left out (one name, one pack). */
int app_balance_count(void);
int app_balance_get(int i, app_balance_view *out);   /* 1, or 0 out of range */
int app_balance_find(const char *name);              /* its place in the list; -1: no pack of that name */
/* The label of the pack of that name ("GX Unleashed v5", "Stock"); the name itself when the list has no such pack; ""
 * for NULL. Stays at its address as a view's texts do. Main thread. */
const char *app_balance_label(const char *name);

/* A stat pack file added (Balance's Add, or a file opened with the program): copied into the Balance folder as
 * NAME.fzstats on the worker when it reads as a pack, then a scan; else the refusal, the launcher's words ("That file
 * can't be read.", "Not a stat pack: ..."). 0, or -1 (no folder). */
int app_balance_add_file(const char *path);
/* The last add's outcome, once: 1 added (its place in the list in *at), -1 refused (why: one plain sentence), 0 none yet */
int app_balance_take_added(int *at, char *why, int n);
/* The player's file of entry i removed from the Balance folder, then a scan. 0, or -1 (not a player's). */
int app_balance_remove(int i);

#ifdef __cplusplus
}
#endif
#endif
