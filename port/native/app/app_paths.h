/* app_paths.h: where the program keeps every file of the player's (README.md "Where files are kept"). The ONE place a
 * folder or a file of the player is named: every module asks here (app_path, app_path_make, app_path_file) and never
 * builds a user path of its own.
 *
 * Two roots:
 *   the user files    (APP_PATH_USER): what the player keeps, shares and brings: Replays, Ghosts, Emblems, Machines
 *                     (the Garage's builds), Modes, Mods, Courses, Screenshots, Import, Saves (the game's save), Balance (stat
 *                     pack files), Textures (texture packs in Dolphin's format: Textures\GFZE01\..., gfx.h
 *                     gfx_texture_packs), Presets (a page's named settings: app_presets.h, a folder a page). Each
 *                     kind a folder under it unless the player gave that kind a folder of its own (Options, STORAGE).
 *   the program files (APP_PATH_PROGRAM): settings.json, the controllers' folder (recomp-user), the caches (APP_PATH_CACHE,
 *                     Aurora's in APP_PATH_AURORA), the logs (APP_PATH_LOGS).
 *   the disc folder   (APP_PATH_DISC): USER/Disc, where a player may put the game's disc image for the first start.
 *
 * The layout, decided once at the start (app_paths_init), the first that applies:
 *   APP_LAYOUT_DATA       --data DIR (an explicit root, it wins): everything in DIR as the launcher's data folder has it
 *                         (settings.json, recomp-user, replays, Modes, emblem, progression, cache); the kinds the
 *                         launcher had none of by the new names (Ghosts, Machines, ...). An existing data folder works
 *                         as it did. menu-dev starts this way (--data data).
 *   APP_LAYOUT_PORTABLE   a portable copy (app_paths_portable): everything in the copy's own folder, by the same names
 *                         in each kind (the user kinds by their names, settings.json, Cache, Logs, recomp-user), whatever
 *                         the window (a hidden run too), nothing in Documents or the system's app-data folders:
 *                           portable.txt   beside the program: the program's folder;
 *                           Velopack's portable zip  the program in `current` with Velopack's `.portable` beside it
 *                                          (its locator's test): the zip's folder, beside `current` (an update replaces
 *                                          `current` whole); updated as an installed copy is (app_update.h). A 0.6.x
 *                                          portable launcher updated into this program has its data in `data` there
 *                                          (Install.cs DataName): app_paths_launcher_data, taken over at the first start;
 *                           (Linux) an AppImage with the runtime's portable home NAME.AppImage.home beside it (APPIMAGE
 *                                          the file, the program inside APPDIR): that folder. The type2 runtime sets HOME
 *                                          to it (and XDG_CONFIG_HOME to NAME.AppImage.config when there is one;
 *                                          `--appimage-portable-home` makes the folder); the program also points
 *                                          XDG_CONFIG_HOME, XDG_CACHE_HOME, XDG_DATA_HOME and XDG_STATE_HOME inside
 *                                          it (unless already there or the .config one), so other libraries' files
 *                                          (Mesa's shader cache, fontconfig's) stay beside the AppImage too.
 *   APP_LAYOUT_INSTALLED  a player's start (a window shown, not a hidden test run): the user files in Documents\Piconet,
 *                         the program files in %LOCALAPPDATA%\Piconet (Cache, Logs in it). Linux: XDG_DOCUMENTS_DIR/Piconet
 *                         (user-dirs.dirs, else ~/Documents), XDG_CONFIG_HOME/piconet (settings.json, recomp-user),
 *                         XDG_CACHE_HOME/piconet, XDG_STATE_HOME/piconet/Logs. Tests reach it with PICONET_DOCUMENTS and
 *                         PICONET_LOCALAPPDATA (both: the two system folders replaced by throwaway ones; Linux the same,
 *                         or HOME/XDG_*), whatever the window.
 *   APP_LAYOUT_NONE       anything else (a headless or hidden run with none of the above: every agent's test): no
 *                         folder at all, nothing written, as the program was before --data.
 *
 * The player's choices (settings.json, read by app_core.cpp, set on Options' STORAGE page): "userDataFolder" (the user
 * files' root), "replayFolder" (the launcher's key: Replays' own folder), "folders": {"ghosts": PATH, ...} (any other
 * kind's own folder), "cacheFolder" (the caches' folder; "cacheMoveFrom" the one before, moved at the next start, before
 * Aurora opens it), "discPath" (the game disc: an ISO/GCM or a folder; the launcher's key). A kind set to a folder of its
 * own stays there when the user files' root moves.
 *
 * Paths are the system's narrow encoding (Windows: the code page, as the rest of the program opens files; a dialog's or a
 * typed UTF-8 path is turned into it: app_path_from_utf8), with the system's separator, never ending in one.
 * Not thread-safe while changing: app_paths_init and app_paths_choose run on the start's thread or the menu's.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_PATHS_H
#define APP_PATHS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__cplusplus) && defined(_WIN32)
#define APP_PATHS_ABI __attribute__((sysv_abi))   /* (a host unit's call into the program's: README-windows.md "Calls") */
#else
#define APP_PATHS_ABI
#endif

enum {
    /* the user files' kinds (folders under APP_PATH_USER, each movable on its own) */
    APP_PATH_REPLAYS, APP_PATH_GHOSTS, APP_PATH_EMBLEMS, APP_PATH_MACHINES, APP_PATH_MODES, APP_PATH_MODS,
    APP_PATH_COURSES, APP_PATH_SCREENSHOTS, APP_PATH_IMPORT, APP_PATH_SAVES, APP_PATH_BALANCE, APP_PATH_TEXTURES,
    APP_PATH_PRESETS,                      /* presets (app_presets.h): a folder a page, Lobby and Practice */
    APP_PATH_USER_KINDS,
    APP_PATH_USER = APP_PATH_USER_KINDS,   /* the user files' root */
    APP_PATH_PROGRAM,                      /* settings.json's folder */
    APP_PATH_INPUT,                        /* the controllers' folder (recomp-user: Config/Dolphin.ini, GCPadNew.ini) */
    APP_PATH_CACHE,                        /* the caches (the replays' index) */
    APP_PATH_AURORA,                       /* Aurora's caches (CACHE/aur, or --aurora-data's) */
    APP_PATH_LOGS,
    APP_PATH_DISC,                         /* the game disc's own folder (USER/Disc): an image put there is offered by the
                                            * first start's disc screen (app_setup.c); it follows the user files' root,
                                            * never moved (the disc kept is read where discPath names it) */
    APP_PATH_KINDS
};
/* the settings' keys of the user kinds: "replays" is the launcher's "replayFolder", the others "folders"."<key>" */
#define APP_PATH_KIND_KEYS {"replays", "ghosts", "emblems", "machines", "modes", "mods", "courses", "screenshots", "import", "saves", "balance", "textures", "presets"}

typedef enum { APP_LAYOUT_NONE, APP_LAYOUT_INSTALLED, APP_LAYOUT_PORTABLE, APP_LAYOUT_DATA } app_layout;
/* which portable copy (APP_LAYOUT_PORTABLE; APP_PORTABLE_NOT in every other layout) */
typedef enum { APP_PORTABLE_NOT, APP_PORTABLE_TXT, APP_PORTABLE_ZIP, APP_PORTABLE_APPIMAGE } app_portable;

/* Once, after the arguments: data_dir --data's (NULL none), player_start 1 for a window shown and not hidden (the
 * start's AURORA_HIDDEN_WINDOW / RECOMP_NO_SHOW say a hidden run: entry_cpu.h app_start_hidden_env, latched at the
 * process's entry). The layout and both roots; nothing made yet. */
APP_PATHS_ABI void app_paths_init(const char *data_dir, int player_start);
APP_PATHS_ABI app_layout app_paths_layout(void);
APP_PATHS_ABI const char *app_paths_layout_name(void);   /* "installed", "portable", "data folder", "none" */
APP_PATHS_ABI app_portable app_paths_portable(void);

/* The player's choices (settings.json; "" the default each). Applied at once: app_path answers from them. */
typedef struct app_paths_chosen {
    char user[520];
    char kind[APP_PATH_USER_KINDS][520];
    char cache[520];
} app_paths_chosen;
APP_PATHS_ABI void app_paths_choose(const app_paths_chosen *c);
APP_PATHS_ABI void app_paths_chosen_get(app_paths_chosen *out);
/* --aurora-data DIR (or --user-dir's DIR/Aurora): Aurora's folder named by the start, which the setting does not move */
APP_PATHS_ABI void app_paths_aurora_given(const char *dir);
APP_PATHS_ABI int app_paths_aurora_is_given(void);

/* A folder ("" none: APP_LAYOUT_NONE, or a kind with no place). */
APP_PATHS_ABI const char *app_path(int kind);
/* The same folder made first (with its parents); "" when there is none or it cannot be made. */
APP_PATHS_ABI const char *app_path_make(int kind);
/* folder/name into out (the folder made first when make); 0, or -1 when the kind has no folder. */
APP_PATHS_ABI int app_path_file(int kind, const char *name, int make, char *out, size_t n);
/* The folder without the player's choice for it (a user kind under the user files' root as chosen) */
APP_PATHS_ABI const char *app_path_default(int kind);
APP_PATHS_ABI int app_path_is_chosen(int kind);   /* the player gave this kind (or the root, the cache) a folder */
APP_PATHS_ABI const char *app_path_name(int kind);   /* the player's word: "Replays", "Your files", "Caches" ... */

/* The 0.6.x launcher's data folder, read (never written) by the first start's take-over (app_setup.h): in the installed
 * layout, under the same local-app-data root PICONET_LOCALAPPDATA replaces in a test (Windows
 * %LOCALAPPDATA%\fzgx-launcher, Linux XDG_DATA_HOME or ~/.local/share/fzgx-launcher, a test's ROOT/fzgx-launcher); in
 * Velopack's portable zip its `data` beside `current` (the 0.6.x portable launcher's, Install.cs); "" in any other
 * layout. Whether it exists is not asked. */
APP_PATHS_ABI const char *app_paths_launcher_data(void);
/* The program's own folder (where the .exe is), with no separator at its end */
APP_PATHS_ABI const char *app_paths_program_dir(void);
/* a path made absolute against the current folder, separators made the system's, none at its end; 0 or -1 */
APP_PATHS_ABI int app_path_absolute(const char *path, char *out, size_t n);
/* a UTF-8 path (a dialog's, typed) into the system's encoding (Windows: its code page); 0, or -1 (a character it lacks) */
APP_PATHS_ABI int app_path_from_utf8(const char *utf8, char *out, size_t n);
/* the other way: a path in the system's encoding into UTF-8 (for a library that takes UTF-8: Aurora's screenshot); 0, or -1 */
APP_PATHS_ABI int app_path_to_utf8(const char *path, char *out, size_t n);
/* 1 when a and b name the same folder (as text: one separator, any case on Windows, absolute first) */
APP_PATHS_ABI int app_path_same(const char *a, const char *b);
/* 1 when `inner` is `outer` or inside it (as text) */
APP_PATHS_ABI int app_path_inside(const char *inner, const char *outer);
/* the folder with its parents made; 0, or -1 */
APP_PATHS_ABI int app_paths_make_dirs(const char *dir);
/* `path` replaced by `finished` (a whole file written beside it): one step, never a moment with neither (Windows
 * MoveFileExA REPLACE_EXISTING | WRITE_THROUGH: narrow names are UTF-8 as the callers' fopen, the manifest's code page;
 * POSIX rename). 0; or -1, `path` as it was (its old file, or none) and `finished` removed. Every "write beside, then
 * name" of a player's file goes through it: a remove of the old first lost both when the rename then failed */
APP_PATHS_ABI int app_file_replace(const char *finished, const char *path);

/* 1 when a folder of the player's is `folder` or inside it: the user files' root or any kind's folder, settings.json's,
 * the controllers', the Disc folder (`why`, n bytes, may be NULL: the first one's word and path); 0 none, or `folder` is
 * "". Asked of a folder something replaces whole (an update replaces Velopack's `current`: app_update.c refuses to while
 * this is 1). Not the caches or the logs: made again. The disc image the settings name (discPath) is app_update.c's */
APP_PATHS_ABI int app_paths_kept_in(const char *folder, char *why, size_t n);
/* 1 when `inner` is `outer` or inside it, as text (app_path_inside) OR as the system resolves both (a junction, a link,
 * Windows' short 8.3 name followed: each path's nearest existing folder resolved, the rest kept); either counts */
APP_PATHS_ABI int app_path_lies_in(const char *inner, const char *outer);

/* Files the program kept beside itself before this layout, taken into the layout's folder once (APP_LAYOUT_DATA,
 * APP_LAYOUT_PORTABLE has them there already): garage-builds.json and garage-emblems.bin into Machines when Machines has
 * none. Copied, read back and compared; the old file is left as it was. Called once at the start. */
APP_PATHS_ABI void app_paths_adopt(void);

/* ---- moving a folder's files (app_paths_move.c): copy, check, then remove the old ----
 * Every file under `from` is copied to the same place under `to` (beside its place as NAME.copying, read back and compared
 * byte for byte, then given its name). A file `to` already has with the same bytes counts as copied; one with other bytes
 * is kept as it is and its old one left (counted "kept"). Only when every file is in and checked are the old files removed,
 * one by one, then their emptied folders (never a folder that still holds anything). A link of any kind (a junction, a
 * symbolic link, any reparse point; Linux a symlink) is never followed, copied or removed: it is counted and left where it
 * is, so its folder stays. Refused before anything is copied (app_move_check): `to` inside `from` or `from` inside `to`,
 * a `from` that holds the program or its settings, and a `to` inside the program's own folder (Velopack's `current`; an
 * installed copy's whole Velopack root, which the uninstall removes), each asked as text and as the system resolves the
 * names (app_path_lies_in: a link, a junction, a subst drive, a share or a short name of the same folder is that
 * folder). An old file goes only when the new one is another file (Windows' volume serial and file index, else the
 * device and the inode): "the same bytes there" never means the file itself. One move at a time, on its own thread. */
typedef struct app_move_state {
    int running, done, failed;    /* done: finished (failed: stopped, `line` says why; nothing of the old was removed) */
    uint64_t bytes, bytes_all;
    int files, files_all;
    int copied, same, kept, links, removed;
    char line[256];               /* one plain line for the player */
} app_move_state;
/* Several folders moved as one (the user files' root: each kind's folder to its new place, e.g. a data folder's
 * "emblem" to the new root's "Emblems"): every pair copied and checked before any old file is removed. Pairs whose
 * `from` does not exist are skipped. Starts moving (0), or -1 with the reason in the state's line (another move running,
 * two folders overlap, too many pairs). */
#define APP_MOVE_PAIRS 16
/* the move's refusals alone, nothing touched: 0 allowed, -1 refused (why: the player's line). A menu asks it before it
 * takes a new folder, so a refused one is never written to the settings */
APP_PATHS_ABI int app_move_check(const char *const *from, const char *const *to, int n, char *why, size_t wn);
APP_PATHS_ABI int app_move_start(const char *const *from, const char *const *to, int n);
APP_PATHS_ABI void app_move_state_get(app_move_state *out);
/* the same move done here, on the caller's thread (the start's cache move, tests); 0 done, -1 failed */
APP_PATHS_ABI int app_move_now(const char *const *from, const char *const *to, int n, app_move_state *out);
/* A copy by the same rules, here: every file copied, read back, compared and named, a file of the same name already
 * there kept as it is, links never followed or copied; nothing of `from` is ever removed or written (the first start's
 * take-over of the launcher's folders). 0 done, -1 failed (out's line says why; what was copied stays) */
APP_PATHS_ABI int app_copy_now(const char *const *from, const char *const *to, int n, app_move_state *out);
/* 1 when the folder holds any file (links counted) */
APP_PATHS_ABI int app_path_has_files(const char *dir);

#ifdef __cplusplus
}
#endif
#endif
