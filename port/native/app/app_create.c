/* app_create.c: Create's program side (menu/menu_create.h; menu/README.md "Create"): the Mods page's list and acts over
 * app_mods.cpp, the Balance page's over app_balance.cpp, each through a C function here (those are host units:
 * README-windows.md "Calls"), the system's dialogs for Add, the folders shown in the system's file browser, the disc as
 * the mods' import reads it, and the mods' files laid over the disc's at the start.
 *
 * Tests (a hidden run opens no dialog): CREATE_TEST_MOD=PATH imports PATH (a .zip, a .7z or a folder) at the menu's
 * first frame, CREATE_TEST_PACK=PATH adds the .fzstats PATH.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "../menu/menu_create.h"
#include "app_balance.h"
#include "app_disc.h"
#include "app_mods.h"
#include "app_paths.h"
#include "app_rt.h"

extern app_disc app_the_disc;
int app_window_shown(void);
int app_dialog_open(int folder, const char *start);   /* app_dialog.cpp */
int app_dialog_take(char *out, size_t n);
int app_dialog_describe(int folder, const char *start, char *out, size_t n);

/* ---- the disc as the mods' import reads it (app_mods.cpp: any thread; the disc's own bytes under a mod's file) ---- */
int app_create_disc_count(void) { return (int)app_the_disc.count; }
int app_create_disc_name(uint32_t n, char *out, uint32_t size)
{
    return n < app_the_disc.count && !app_the_disc.e[n].dir ? app_disc_name(&app_the_disc, n, out, size) : -1;
}
int32_t app_create_disc_entry(const char *path)
{
    const int32_t n = app_disc_entry_from(&app_the_disc, 0, path);
    return n > 0 && !app_the_disc.e[n].dir ? n : -1;
}
uint32_t app_create_disc_length(uint32_t n) { return app_disc_stock_length(&app_the_disc, n); }
int64_t app_create_disc_read(uint32_t n, void *buf, uint32_t len) { return app_disc_read_stock(&app_the_disc, n, 0, buf, len); }

/* ---- the start: the files of the mods that are on over the disc's (before the game's first read): Classic's process
 * (`offline`, app_original_on) the offline set, every data file of theirs; Piconet's the guarded set (app_mods.h) ---- */
void app_create_boot(int offline)
{
    app_mods_open(app_path(APP_PATH_MODS), offline);
    const int n = app_mods_overlay_count();
    int laid = 0, absent = 0, unread = 0;
    for (int i = 0; i < n; i++) {
        const char *disc, *host;
        uint32_t size;
        char path[1100];
        if (!app_mods_overlay_get(i, &disc, &host, &size))
            continue;
        snprintf(path, sizeof path, "/%s", disc);
        const int32_t e = app_disc_entry_from(&app_the_disc, 0, path);
        if (e <= 0 || app_the_disc.e[e].dir)
            absent++;                                      /* (a file the disc does not have: passed over) */
        else if (!host[0] || app_disc_overlay(&app_the_disc, (uint32_t)e, host, size) != 0)
            unread++;
        else
            laid++;
    }
    if (n)
        fprintf(stderr, "mods: %d files of the mods that are on laid over the disc's (%d not on the disc, %d with no file to read)%s\n",
                laid, absent, unread, offline ? ": Classic's offline set" : "");
}

/* ---- a folder in the system's file browser ---- */
static void show_folder(const char *dir)
{
    if (!dir || !dir[0])
        return;
#ifdef _WIN32
    if (!app_window_shown()) {   /* a hidden run (an agent's): no window of Explorer's on the PC's desktop */
        app_say("create: the folder %s (not shown: a hidden run)", dir);
        return;
    }
    char cmd[700];
    snprintf(cmd, sizeof cmd, "explorer.exe \"%s\"", dir);
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si), si.cb = sizeof si;
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    else
        app_say("create: the folder %s cannot be shown", dir);
#else
    app_say("create: the folder is %s", dir);
#endif
}

/* ---- the dialogs (one at a time: app_dialog.cpp keeps one answer) ---- */
enum { ASK_NONE, ASK_MOD, ASK_PACK };
static int s_ask;
static char s_pack_notice[160];
static uint32_t s_pack_version = 1;

/* the system's dialog of kind `dialog` (app_dialog.cpp: 4 a mod's .zip or .7z, 7 a mod's folder, 5 a .fzstats), the
 * launcher's own pickers' titles and filters; a hidden run opens none and says what it would have asked */
static void ask(int what, int dialog, const char *button)
{
    if (s_ask)
        return;
    char said[400];
    app_dialog_describe(dialog, NULL, said, sizeof said);
    if (!app_window_shown())
        app_say("create: %s: would ask: %s (none in a hidden run)", button, said);
    else if (app_dialog_open(dialog, NULL) == 0)
        s_ask = what;
}

/* ---- MODS ---- */
static void mods_get(menu_mods_view *out) { app_mods_view(out); }
static const uint8_t *mods_picture(const char *id) { return app_mods_picture(id); }
static int mods_machine(const char *name) { return app_mods_machine(name); }
static void mods_tree(const char *id, menu_tree_view *out) { app_mods_tree(id, out); }
static void mods_act(int act, const char *id, const char *text)
{
    if (act == MC_ADD_FILE)
        ask(ASK_MOD, 4, "Import...");
    else if (act == MC_ADD_FOLDER)
        ask(ASK_MOD, 7, "Folder...");
    else if (act == MC_SHOW)
        show_folder(app_path_make(APP_PATH_MODS));
    else
        app_mods_act(act, id, text);
}

/* ---- BALANCE ---- */
#define PACKS_MOST 256
static mc_pack s_packs[PACKS_MOST];
static void balance_get(menu_balance_view *out)
{
    memset(out, 0, sizeof *out);
    int n = app_balance_count();
    if (n > PACKS_MOST)
        n = PACKS_MOST;
    for (int i = 0; i < n; i++) {
        app_balance_view v;
        mc_pack *p = &s_packs[i];
        memset(p, 0, sizeof *p);
        if (!app_balance_get(i, &v))
            continue;
        snprintf(p->name, sizeof p->name, "%s", v.name);
        snprintf(p->label, sizeof p->label, "%s", v.label);
        snprintf(p->author, sizeof p->author, "%s", v.author);
        snprintf(p->file, sizeof p->file, "%s", v.file);
        p->group = v.group == APP_BALANCE_STOCK ? MC_PACK_STOCK : v.group == APP_BALANCE_BUILT_IN ? MC_PACK_BUILT_IN : MC_PACK_YOURS;
    }
    out->version = s_pack_version, out->count = n, out->rows = s_packs;
    snprintf(out->notice, sizeof out->notice, "%s", s_pack_notice);
    snprintf(out->folder, sizeof out->folder, "%s", app_balance_folder());
}
static void balance_act(int act, int i)
{
    if (act == MB_READ)
        app_balance_scan();
    else if (act == MB_ADD)
        ask(ASK_PACK, 5, "Add");
    else if (act == MB_REMOVE)
        app_balance_remove(i);
    else if (act == MB_SHOW)
        show_folder(app_path_make(APP_PATH_BALANCE));
}

/* app_menu.c, at the start: the pages' pointers */
void app_create_start(void)
{
    menu_mods_get = mods_get, menu_mods_act = mods_act, menu_mods_picture = mods_picture;
    menu_mods_machine = mods_machine, menu_mods_tree = mods_tree;
    menu_balance_get = balance_get, menu_balance_act = balance_act;
}

/* app_menu.c, once a frame: the workers' finished jobs, a dialog's answer, a test's files */
void app_create_frame(void)
{
    static int s_tested;
    if (!s_tested) {
        s_tested = 1;
        const char *m = getenv("CREATE_TEST_MOD"), *p = getenv("CREATE_TEST_PACK");
        if (m && *m)
            app_mods_act(MC_ADD_PATH, NULL, m);
        if (p && *p && app_balance_add_file(p) != 0)
            app_say("create: %s is not added: no Balance folder", p);
    }
    app_mods_frame();
    if (app_balance_frame())
        s_pack_version++;
    int at;
    char why[160];
    const int added = app_balance_take_added(&at, why, (int)sizeof why);
    if (added) {
        snprintf(s_pack_notice, sizeof s_pack_notice, "%s", added < 0 ? why : "");
        s_pack_version++;
    }
    if (!s_ask)
        return;
    char path[1040];
    const int r = app_dialog_take(path, sizeof path);
    if (r == 0)
        return;                                            /* (the dialog still open) */
    const int what = s_ask;
    s_ask = ASK_NONE;
    if (r < 0)
        return;                                            /* (closed with nothing) */
    if (what == ASK_MOD)
        app_mods_act(MC_ADD_PATH, NULL, path);
    else if (app_balance_add_file(path) != 0)
        snprintf(s_pack_notice, sizeof s_pack_notice, "No Balance folder"), s_pack_version++;
}
