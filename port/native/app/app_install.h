/* app_install.h: what kind of copy this program is, Velopack's hooks, and the program's file types (.fzrp, .fzmode) in
 * the player's own registry. The launcher's design in C: Launcher.Core Files/Install.cs (installed / portable / dev),
 * Launcher.App ReplayOpening.cs (the hooks), Launcher.Core ReplayFileType.cs (the values, who owns a type, the store).
 * handbook/app.md "Updates and the package".
 *
 * The kinds of copy (app_install_of):
 *   installed  Velopack's layout around the program, as Velopack's own locator finds it: the program in a folder named
 *              `current`, Velopack's `Update.exe` in the folder above, the package's `sq.version` beside the program,
 *              and no `.portable` above (Setup's %LOCALAPPDATA%\PACKID). Updated (app_update.h); owns the file types.
 *   portable   Velopack's portable zip (the same layout with `.portable` above `current`: it updates too), or a copy
 *              with app_paths' portable.txt beside the program. Its hooks write no file types: only the player's
 *              word does (app_install_types_claim). Left to the rule (app_types_takes, the launcher's), it would take
 *              them only from nobody, from a program that has gone, or from another portable copy.
 *   AppImage   (Linux) Velopack's AppImage: the program in the AppImage's `usr/bin` with Velopack's `sq.version` and
 *              `UpdateNix` beside it, run by the AppImage's runtime (APPDIR its mount, APPIMAGE the file). Updated
 *              (UpdateNix replaces the AppImage file); owns the file types as an installed copy does. A file named
 *              *.AppImage (another copy's, as a .desktop names it) is one too.
 *   dev        anything else (a build folder, menu-dev, a test's copy, an AppImage's folder extracted and run without
 *              it): never takes the types, never updates.
 *
 * Velopack's hooks (app_install_hook, the first thing main does): Setup, an update and the uninstaller start the
 * program with one of these words, and the program answers at once with no window, no log file and no folder made:
 *   --veloapp-install V    the file types registered for this program (a portable copy: none, app_paths.h)
 *   --veloapp-updated V    the same (the 0.6.x launcher's stub `Piconet Launcher.exe` beside `current` stays: the TODO
 *                          in app_install_hook says why)
 *   --veloapp-obsolete V   nothing (the old version's last word before the update)
 *   --veloapp-uninstall V  this program's registration of the types taken away (another program's left)
 *
 * On Linux the same hooks and rules write the desktop's own form instead of the registry (the XDG store below): a .desktop
 * file, a shared-mime-info package and the defaults in mimeapps.list in the player's XDG folders. Velopack runs no
 * hooks for an AppImage, so an AppImage copy's start claims them too (app_install_start: a player's start, or a test's
 * profile; never under WSL, whose desktop would put them on Windows' Start menu).
 *
 * The test variable: PICONET_TEST_CLASSES=FILE makes the store a text file (one value a line: key TAB name TAB
 * value), so that a test's hook never writes the PC's own registry or XDG folders. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#ifndef APP_INSTALL_H
#define APP_INSTALL_H

#include <stddef.h>

typedef enum { APP_INSTALL_DEV, APP_INSTALL_PORTABLE, APP_INSTALL_INSTALLED, APP_INSTALL_APPIMAGE } app_install_kind;

typedef struct app_install {
    app_install_kind kind;
    int velopack;          /* Velopack's layout (installed, its portable zip, an AppImage): updated by Velopack */
    char program[1024];    /* the program file, its full path (Windows: '\' separators) */
    char root[1024];       /* Velopack's root: the folder above `current`; an AppImage's file ("" none) */
    /* Velopack's places for this copy (velopack only), as its own locator finds them: Windows ROOT\current,
     * ROOT\Update.exe, ROOT\packages, current\sq.version; an AppImage APPDIR/usr/bin, its UpdateNix, sq.version there,
     * and /var/tmp/velopack/ID/packages */
    char current[1024], update_exe[1100], packages[1100], manifest[1100];
    /* the package's sq.version (Velopack's manifest beside the program): its id, version, channel, main program */
    char id[128], version[64], channel[64], main_exe[128];
} app_install;

/* the copy whose program file is `program` (a full path). 0, or -1 (no such file) */
int app_install_of(const char *program, app_install *out);
/* this program's (made once) */
const app_install *app_install_this(void);
const char *app_install_kind_name(app_install_kind k);   /* "installed", "portable", "AppImage", "dev" */
/* what the desktop starts for the copy (the file types' program): the program file, an AppImage copy's AppImage file */
const char *app_install_launch(const app_install *in);

/* main's first call: 1 when argv[1] is one of Velopack's hook words (answered: main returns 0 at once) */
int app_install_hook(int argc, char **argv);
/* (Linux) after the paths, at a start with the player's folders: an AppImage copy claims the file types in the XDG
 * store (only what differs written; the desktop's databases updated on a thread of their own). One log line when
 * something was written or refused; nothing elsewhere (Windows: Velopack's hooks do it) */
void app_install_start(int player_start);

/* The file types when the player asks (Options > Storage > File types: a portable copy's only way to them; its hooks
 * write none). state: 1 both this copy's, 2 another program has one, 0 nobody's, -1 not here (a dev copy; Linux outside
 * a test's classes file: an AppImage copy's start claims them). claim: both types this copy's, whoever had them; the
 * values written, or -1 (not here, a write failed). PICONET_TEST_CLASSES makes the store its file, as for the hooks. */
int app_install_types_state(void);
int app_install_types_claim(void);

/* ---- the player's file types (HKEY_CURRENT_USER\Software\Classes): ReplayFileType.cs for each type ---- */

/* The store: one interface, two forms of the values, three bodies.
 *   The registry's form (Windows): keys are paths under Software\Classes, a value's name "" its default value
 *   (ReplayFileType.Values: five a type).
 *   The XDG form (Linux): keys are files under the player's XDG data or config folder ("data/applications/piconet.desktop",
 *   "data/mime/packages/piconet.xml": the name "" the file's whole text; "config/mimeapps.list": the name
 *   "[Section]key" one line of it, the rest of the file left as it is). Both types are one registration there: one
 *   .desktop file names the program and both MIME types (app_mime_types), so its owner is both types' owner.
 * Bodies: the registry (Windows), the XDG folders (Linux: XDG_DATA_HOME / XDG_CONFIG_HOME, else ~/.local/share and
 * ~/.config; a test's profile, PICONET_LOCALAPPDATA, its data/ and config/), or a table in memory of either form (tests;
 * PICONET_TEST_CLASSES's file is read into one and written back). */
typedef struct app_classes app_classes;
app_classes *app_classes_registry(void);                  /* NULL on another system than Windows */
app_classes *app_classes_table(void);                     /* a new empty table of the registry's form (app_classes_free) */
app_classes *app_classes_table_xdg(void);                 /* a new empty table of the XDG form */
/* (Linux) the player's XDG folders (NULL: no HOME and no XDG folder named). icon_png: the program's icon, copied to
 * data/icons/hicolor/256x256/apps/piconet.png with the .desktop file (NULL none). Freed by app_classes_free, which
 * updates the desktop's databases (update-mime-database, update-desktop-database, found on PATH, never installed)
 * when something was written: waited for when `wait`, else on a thread of their own */
app_classes *app_classes_xdg(const char *icon_png, int wait);
int app_classes_is_xdg(app_classes *s);                   /* the XDG form */
const char *app_classes_where(app_classes *s);            /* the XDG body's data folder ("" another body) */
int app_classes_load(app_classes *t, const char *file);   /* a table's values from FILE (none: empty); 0, -1 */
int app_classes_save(app_classes *t, const char *file);   /* 0, -1 */
void app_classes_free(app_classes *s);
int app_classes_read(app_classes *s, const char *key, const char *name, char *out, size_t n);   /* 1 found, 0 none */
int app_classes_count(app_classes *s);                    /* a table's values (tests) */
int app_classes_failed(app_classes *s);                   /* a write or delete of the registry failed since made */

/* the program's types: .fzrp (Piconet.Replay, "Piconet replay": the launcher's, taken over as it is) and .fzmode
 * (Piconet.Mode, "Piconet game mode"); on Linux the MIME types application/x-piconet-replay and -mode */
enum { APP_TYPES = 2 };
typedef struct app_file_type {
    const char *ext, *prog_id, *what;   /* ".fzrp", "Piconet.Replay", "replay" (shown "Piconet replay") */
    const char *mime;                   /* "application/x-piconet-replay" */
} app_file_type;
extern const app_file_type app_file_types[APP_TYPES];

/* the program the type's open command names now, into out; 0 none */
int app_types_owner(app_classes *s, const app_file_type *t, char *out, size_t n);
/* ReplayFileType.Takes: whether the copy `in` takes type t now (installed and AppImage always; portable unless the owner
 * is an installed copy or an AppImage that is there; dev never). The values name app_install_launch(in) */
int app_types_takes(app_classes *s, const app_file_type *t, const app_install *in);
/* ReplayFileType.Claim for each type the copy takes: only the values that differ written. The values written */
int app_types_claim(app_classes *s, const app_install *in);
/* ReplayFileType.Release for each type whose owner is `program`. The types taken away */
int app_types_release(app_classes *s, const char *program);
/* the same program file (Windows' paths: case and '/' against '\' do not count) */
int app_same_program(const char *a, const char *b);

#endif
