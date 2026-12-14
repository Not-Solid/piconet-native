/* menu_storage.c: Options' STORAGE page's rows (menu_storage.h).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu_storage.h"
#include "menu_confirm.h"
#include "app_core.h"
#include "app_paths.h"
#include "app_disc.h"
#include "app_modes.h"
#include "app_presets.h"
#include "menu_emblem.h"
#include "menu_progress.h"

int app_dialog_open(int folder, const char *start);   /* app_dialog.cpp */
int app_dialog_take(char *out, size_t n);
void app_menu_open_folder(const char *dir);             /* app_menu.c: the system's file browser (not in a hidden run) */
int app_install_types_state(void);                      /* app_install.h: File types */
int app_install_types_claim(void);
extern const char *app_start_disc;                      /* app_main.c: the disc this start opened */

#define CONFIRM_MOVE 0x5701
#define PATH_N 1040

static struct {
    int asking;                         /* the item whose move is asked */
    app_storage next;                   /* the storage as it will be */
    int npairs;
    char from[APP_MOVE_PAIRS][PATH_N], to[APP_MOVE_PAIRS][PATH_N];
    int browsing;                       /* the item a dialog is open for (0 none) */
    int moving;                         /* the item a move runs for (0 none) */
    int said_item;
    double now;
    char said[256];                     /* the last outcome, shown on its row's line */
} S;

static int kind_of(int item)
{
    if (item == MENU_OPT_ST_USER)
        return APP_PATH_USER;
    if (item >= MENU_OPT_ST_KIND0 && item < MENU_OPT_ST_KIND0 + APP_PATH_USER_KINDS)
        return item - MENU_OPT_ST_KIND0;
    if (item == MENU_OPT_ST_CACHE)
        return APP_PATH_CACHE;
    if (item == MENU_OPT_ST_PROGRAM)
        return APP_PATH_PROGRAM;
    return -1;
}
int mst_is_item(int item)
{
    return (item >= MENU_OPT_ST_USER && item <= MENU_OPT_ST_PROGRAM) || item == MENU_OPT_ST_LAYOUT || item == MENU_OPT_ST_FILE_TYPES;
}
/* the rows shown while Advanced is off: Game disc, Layout, Your files, Replays, File types (a portable copy's) */
static int is_basic(int item)
{
    return item == MENU_OPT_ST_DISC || item == MENU_OPT_ST_USER || item == MENU_OPT_ST_KIND0 + APP_PATH_REPLAYS ||
           item == MENU_OPT_ST_LAYOUT || item == MENU_OPT_ST_FILE_TYPES;
}
const char *mst_ok_word(int item)
{
    if (item == MENU_OPT_ST_PROGRAM)
        return "Open";
    if (item == MENU_OPT_ST_FILE_TYPES && app_install_types_state() != 1)
        return "Set";
    return NULL;
}
/* a kind of the hidden rows kept in a folder of its own (it still applies: Your files' line says so) */
static int hidden_kept_elsewhere(void)
{
    for (int k = 0; k < APP_PATH_USER_KINDS; k++)
        if (!is_basic(MENU_OPT_ST_KIND0 + k) && app_path_is_chosen(k))
            return 1;
    return 0;
}

static void say(int item, const char *line)
{
    S.said_item = item;
    snprintf(S.said, sizeof S.said, "%s", line);
    fprintf(stderr, "storage: %s\n", line);
}
static void shown(char *out, size_t n, const char *path)
{
    const size_t k = strlen(path);
    if (k < n)
        snprintf(out, n, "%s", path);
    else
        snprintf(out, n, "...%s", path + k - (n - 4));
}
static void upper(char *s)
{
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z')
            *s = (char)(*s - 'a' + 'A');
}

int mst_look(int item, menu_opt_look *o)
{
    memset(o, 0, sizeof *o);
    if (app_paths_layout() == APP_LAYOUT_NONE) {
        if (item != MENU_OPT_ST_USER)
            return 1;
        o->kind = MENU_OPT_ACTION;
        snprintf(o->value, sizeof o->value, "None");
        snprintf(o->line, sizeof o->line, "This run keeps no files (a test run without a data folder).");
        return 0;
    }
    app_settings set;
    app_settings_get(&set);
    if (!set.storage_advanced && !is_basic(item) && S.moving != item)
        return 1;   /* (Advanced off: not shown; a folder chosen for it still applies) */
    if (item == MENU_OPT_ST_LAYOUT) {   /* (which layout runs: a value, app_paths.h) */
        o->kind = MENU_OPT_ACTION;
        const app_layout l = app_paths_layout();
        snprintf(o->value, sizeof o->value, "%s", l == APP_LAYOUT_PORTABLE ? "Portable" : l == APP_LAYOUT_DATA ? "Data folder" : "Installed");
        if (l == APP_LAYOUT_INSTALLED)
            snprintf(o->line, sizeof o->line, "Your files: %.110s. Settings: %.110s", app_path(APP_PATH_USER), app_path(APP_PATH_PROGRAM));
        else
            snprintf(o->line, sizeof o->line, "Everything in %.220s", app_path_default(APP_PATH_USER));
        return 0;
    }
    if (item == MENU_OPT_ST_FILE_TYPES) {   /* (a portable copy's types only by the player's word) */
        const int t = app_paths_layout() == APP_LAYOUT_PORTABLE ? app_install_types_state() : -1;
        if (t < 0)
            return 1;
        o->kind = MENU_OPT_ACTION;
        snprintf(o->value, sizeof o->value, "%s", t == 1 ? "This copy" : t == 2 ? "Another copy" : "None");
        snprintf(o->line, sizeof o->line, "%s", t == 1 ? "Replays (.fzrp) and modes (.fzmode) open in this copy."
                                                       : "A: replays (.fzrp) and modes (.fzmode) open in this copy.");
        if (S.said_item == item && S.said[0])
            snprintf(o->line, sizeof o->line, "%s", S.said);
        return 0;
    }
    app_storage st;
    app_settings_get_storage(&st);
    app_move_state m;
    app_move_state_get(&m);
    const int k = kind_of(item);
    o->kind = MENU_OPT_PATH;
    if (item == MENU_OPT_ST_DISC) {
        char now[PATH_N];
        if (app_path_absolute(st.disc[0] ? st.disc : app_start_disc ? app_start_disc : "", now, sizeof now) != 0)
            now[0] = 0;   /* (shown with the system's separators) */
        shown(o->value, sizeof o->value, now);
        snprintf(o->path, sizeof o->path, "%s", now);
        if (st.disc[0] && app_start_disc && strcmp(st.disc, app_start_disc))
            snprintf(o->line, sizeof o->line, "%.200s is used from the next start.", st.disc);
        else
            snprintf(o->line, sizeof o->line, "The game: a disc image (ISO, GCM) or an extracted folder. %.160s", now);
    } else if (item == MENU_OPT_ST_PROGRAM) {
        o->kind = MENU_OPT_ACTION;
        shown(o->value, sizeof o->value, app_path(APP_PATH_PROGRAM));
        snprintf(o->line, sizeof o->line, "Settings, controllers and logs: %.180s. A opens it.", app_path(APP_PATH_PROGRAM));
    } else if (item == MENU_OPT_ST_CACHE) {
        if (app_paths_aurora_is_given()) {
            o->fixed = 1;
            shown(o->value, sizeof o->value, app_path(APP_PATH_AURORA));
            snprintf(o->line, sizeof o->line, "Set by the start file: %.200s", app_path(APP_PATH_AURORA));
        } else {
            shown(o->value, sizeof o->value, app_path(APP_PATH_CACHE));
            snprintf(o->path, sizeof o->path, "%s", app_path(APP_PATH_CACHE));
            if (st.cache_from[0])
                snprintf(o->line, sizeof o->line, "Moved here at the next start: %.190s", app_path(APP_PATH_CACHE));
            else
                snprintf(o->line, sizeof o->line, "Prepared graphics, made again when missing. %.190s", app_path(APP_PATH_CACHE));
        }
    } else if (k >= 0) {
        shown(o->value, sizeof o->value, app_path(k));
        snprintf(o->path, sizeof o->path, "%s", app_path(k));
        if (k == APP_PATH_USER && !set.storage_advanced && hidden_kept_elsewhere())
            snprintf(o->line, sizeof o->line, "Some kinds are kept elsewhere: Advanced. Everything else: %.170s", app_path(k));
        else if (k == APP_PATH_USER)
            snprintf(o->line, sizeof o->line, "Your replays, ghosts, emblems, machines, modes, mods, courses, screenshots and saves: %.150s",
                     app_path(k));
        else if (app_path_is_chosen(k))
            snprintf(o->line, sizeof o->line, "Its own folder: %.200s. Y puts it back in your files.", app_path(k));
        else
            snprintf(o->line, sizeof o->line, "In your files: %.220s", app_path(k));
    } else
        return 1;
    if (S.moving == item && (m.running || m.done)) {
        o->busy = m.running;
        if (m.running) {
            const unsigned pct = m.bytes_all ? (unsigned)(m.bytes * 100 / m.bytes_all) : 0;
            snprintf(o->value, sizeof o->value, "Moving: %u%%", pct > 100 ? 100 : pct);
            snprintf(o->line, sizeof o->line, "%s %d of %d files.", m.line, m.files, m.files_all);
        } else
            snprintf(o->line, sizeof o->line, "%s", m.line);
    } else if (S.said_item == item && S.said[0])
        snprintf(o->line, sizeof o->line, "%s", S.said);
    return 0;
}

static void folders_again(void);
/* the move's refusals (app_paths.h app_move_check: the folders as the system resolves them, the program's own folder)
 * asked of the pairs S.from/S.to before the question and before the new folders are taken: 1 refused, the check's own
 * line said on the row's line as the page's other refusals are (say) */
static int refused(int item)
{
    const char *from[APP_MOVE_PAIRS], *to[APP_MOVE_PAIRS];
    for (int i = 0; i < S.npairs; i++)
        from[i] = S.from[i], to[i] = S.to[i];
    char why[256];
    if (app_move_check(from, to, S.npairs, why, sizeof why) == 0)
        return 0;
    say(item, why);
    return 1;
}
/* the storage with `item` set to `path` ("" the default), the folders it would give, and the move it asks */
static void apply(int item, const char *path)
{
    app_move_state m;
    app_move_state_get(&m);
    if (m.running) {
        say(item, "A move is under way: wait for it to finish.");
        return;
    }
    char abs[PATH_N] = "";
    if (path[0] && app_path_absolute(path, abs, sizeof abs) != 0) {
        say(item, "That is not a path.");
        return;
    }
    {   /* the default's own folder typed in: the default (it then follows Your files when they move) */
        const int dk = item == MENU_OPT_ST_CACHE ? APP_PATH_CACHE : kind_of(item);
        if (abs[0] && dk >= 0 && item != MENU_OPT_ST_DISC && app_path_same(abs, app_path_default(dk)))
            abs[0] = 0;
    }
    app_storage st;
    app_settings_get_storage(&st);
    if (item == MENU_OPT_ST_DISC) {
        char why[256];
        if (abs[0] && app_disc_probe(abs, why, sizeof why) != 0) {
            say(item, why);
            return;
        }
        snprintf(st.disc, sizeof st.disc, "%s", abs);
        say(item, app_settings_put_storage(&st) == 0 ? (abs[0] ? "The game disc is used from the next start."
                                                               : "The start file's disc is used from the next start.")
                                                     : "settings.json could not be written.");
        return;
    }
    if (item == MENU_OPT_ST_CACHE) {
        if (app_paths_aurora_is_given()) {
            say(item, "The start file names the graphics cache: it stays there.");
            return;
        }
        if (abs[0] && !app_path_same(abs, app_path(APP_PATH_CACHE)) &&
            (app_path_inside(abs, app_path(APP_PATH_CACHE)) || app_path_inside(app_path(APP_PATH_CACHE), abs))) {
            say(item, "Choose a folder outside the cache's folder.");
            return;
        }
        const char *was = app_path(APP_PATH_CACHE);
        char old[PATH_N];
        snprintf(old, sizeof old, "%s", st.cache_from[0] ? st.cache_from : was);
        snprintf(st.paths.cache, sizeof st.paths.cache, "%s", abs);
        app_paths_chosen keep;
        app_paths_chosen_get(&keep);
        app_paths_chosen next = keep;
        snprintf(next.cache, sizeof next.cache, "%s", abs);
        app_paths_choose(&next);
        const int same = app_path_same(old, app_path(APP_PATH_CACHE));
        app_paths_choose(&keep);   /* (the cache in use stays until the next start) */
        snprintf(st.cache_from, sizeof st.cache_from, "%s", same ? "" : old);
        say(item, app_settings_put_storage(&st) != 0 ? "settings.json could not be written."
                  : same ? "The graphics cache stays where it is." : "The graphics cache moves at the next start.");
        return;
    }
    const int k = kind_of(item);
    if (k < 0 || k == APP_PATH_PROGRAM)
        return;
    /* the folders before and after */
    char before[APP_PATH_KINDS][PATH_N];
    for (int i = 0; i <= APP_PATH_USER; i++)
        snprintf(before[i], PATH_N, "%s", app_path(i));
    if (k == APP_PATH_USER)
        snprintf(st.paths.user, sizeof st.paths.user, "%s", abs);
    else
        snprintf(st.paths.kind[k], sizeof st.paths.kind[k], "%s", abs);
    app_paths_chosen keep;
    app_paths_chosen_get(&keep);
    app_paths_choose(&st.paths);
    S.npairs = 0;
    int files = 0;
    for (int i = 0; i < APP_PATH_USER_KINDS; i++) {
        if (app_path_same(before[i], app_path(i)))
            continue;
        if (app_path_inside(app_path(i), before[i]) || app_path_inside(before[i], app_path(i))) {
            app_paths_choose(&keep);
            say(item, "The new folder is inside the old one (or the old inside the new). Choose another.");
            return;
        }
        if (S.npairs < APP_MOVE_PAIRS) {
            snprintf(S.from[S.npairs], PATH_N, "%s", before[i]);
            snprintf(S.to[S.npairs], PATH_N, "%s", app_path(i));
            files += app_path_has_files(before[i]);
            S.npairs++;
        }
    }
    if (S.npairs && refused(item)) {   /* (the move's own refusals: never asked about, never written to settings.json) */
        app_paths_choose(&keep);
        S.npairs = 0;
        return;
    }
    app_paths_choose(&keep);   /* (until the question is answered) */
    S.next = st;
    if (!S.npairs) {
        app_paths_choose(&st.paths);
        app_settings_put_storage(&st);
        say(item, "Nothing changes: that is the same folder.");
        return;
    }
    if (!files) {   /* nothing to move: the new folders at once */
        app_paths_choose(&st.paths);
        say(item, app_settings_put_storage(&st) == 0 ? "New files go to the new folder." : "settings.json could not be written.");
        folders_again();
        return;
    }
    char q[96];
    snprintf(q, sizeof q, "MOVE YOUR %s TO THE NEW FOLDER?", k == APP_PATH_USER ? "FILES" : app_path_name(k));
    upper(q);
    S.asking = item;
    mcf_ask(CONFIRM_MOVE, q, S.now);
    say(item, "YES: copied, checked, then removed from the old folder. NO: they stay there, new ones go to the new.");
}

/* the modules that keep a folder from the start take the new ones */
static void folders_again(void)
{
    app_modes_open(app_path(APP_PATH_MODES));
    app_modes_scan();
    app_presets_open(app_path(APP_PATH_PRESETS));   /* (its lists read again from the new folder: app_presets.h) */
    progress_set_folder(app_path(APP_PATH_SAVES));
    emblem_own_open(app_path(APP_PATH_EMBLEMS), NULL);
}

static void answered(int yes)
{
    const int item = S.asking;
    S.asking = 0;
    app_paths_choose(&S.next.paths);
    if (app_settings_put_storage(&S.next) != 0) {
        say(item, "settings.json could not be written: nothing changed.");
        return;
    }
    folders_again();
    if (!yes) {
        say(item, "Your files stay in the old folder. New files go to the new one.");
        return;
    }
    const char *from[APP_MOVE_PAIRS], *to[APP_MOVE_PAIRS];
    for (int i = 0; i < S.npairs; i++)
        from[i] = S.from[i], to[i] = S.to[i];
    if (app_move_start(from, to, S.npairs) == 0)
        S.moving = item, S.said_item = 0;
    else {
        app_move_state m;
        app_move_state_get(&m);
        say(item, m.line);
    }
}

void mst_text(int item, const char *utf8)
{
    char p[PATH_N];
    if (app_path_from_utf8(utf8, p, sizeof p) != 0) {
        say(item, "That path has a character this system cannot use in a folder's name.");
        return;
    }
    apply(item, p);
}
void mst_default(int item)
{
    if (item == MENU_OPT_ST_PROGRAM)
        return;
    apply(item, "");
}
void mst_browse(int item)
{
    if (item == MENU_OPT_ST_PROGRAM || (item == MENU_OPT_ST_CACHE && app_paths_aurora_is_given()))
        return;
    const int k = kind_of(item);
    const char *start = k >= 0 ? app_path(k) : NULL;
    char disc_at[PATH_N];
    if (item == MENU_OPT_ST_DISC) {   /* (the folder of the disc it has now: never the system's last place) */
        app_storage st;
        app_settings_get_storage(&st);
        start = NULL;
        if (app_path_absolute(st.disc[0] ? st.disc : app_start_disc ? app_start_disc : "", disc_at, sizeof disc_at) == 0) {
            char *cut = strrchr(disc_at, '\\');
            char *cut2 = strrchr(disc_at, '/');
            if (cut2 && (!cut || cut2 > cut))
                cut = cut2;
            if (cut && cut > disc_at)
                *cut = 0, start = disc_at;
        }
    }
    if (app_dialog_open(item != MENU_OPT_ST_DISC, start) == 0)
        S.browsing = item;
    else
        say(item, "This system has no folder dialog: type the path (A).");
}
void mst_open(int item)
{
    if (item == MENU_OPT_ST_FILE_TYPES) {
        const int w = app_install_types_claim();
        say(item, w < 0 ? "The file types could not be written." : "Replays (.fzrp) and modes (.fzmode) open in this copy.");
        return;
    }
    const int k = kind_of(item);
    if (k >= 0 && *app_path_make(k))
        app_menu_open_folder(app_path(k));
}

void mst_update(double now)
{
    S.now = now;
    if (S.browsing) {
        char p[PATH_N];
        const int r = app_dialog_take(p, sizeof p);
        if (r) {
            const int item = S.browsing;
            S.browsing = 0;
            if (r > 0)
                apply(item, p);
        }
    }
    if (S.asking) {
        const int a = mcf_take(CONFIRM_MOVE);
        if (a != MCF_NONE)
            answered(a == MCF_YES);
    }
    if (S.moving) {
        app_move_state m;
        app_move_state_get(&m);
        if (m.done && !m.running) {
            folders_again();
            say(S.moving, m.line);
            S.moving = 0;
        }
    }
}
