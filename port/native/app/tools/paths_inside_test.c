/* paths_inside_test.c: app_paths_kept_in (app_paths.h), the question an update asks before it replaces Velopack's
 * `current` whole: is a folder of the player's in it? On hand-made folders under DIR, Windows and Linux alike: the
 * installed layout with nothing chosen (never in it), Modes chosen inside `current` and outside it, and the path forms
 * that could fool a compare of text: another letter case, a trailing separator, the other slash, a sibling whose name
 * only starts with the folder's (`current2`, `Piconet-old` beside `Piconet`), exactly the folder, Windows' short 8.3
 * name (when the volume makes them), a junction (Windows; `mklink /J`, no rights needed) or a symbolic link (Linux) that
 * leads into it, and one inside it that leads out (counted as inside all the same: either form inside is inside).
 *   Linux:   cc -I port/native/app port/native/app/tools/paths_inside_test.c port/native/app/app_paths.c -o T && T DIR
 *   Windows: `. port/native/tools/win-toolchain.sh`, then clang $WIN_T $WIN_INC -I port/native/app -c of this file and
 *            app_paths.c, lld-link of both with $WIN_LIBPATH user32 kernel32 shell32 ucrt vcruntime msvcrt
 *            /subsystem:console, then T.exe DIR (on a volume that makes 8.3 names for the short-name case: C:, not D:)
 * DIR: a new folder (left there). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#define SEP "\\"
#else
#include <unistd.h>
#define SEP "/"
#endif

#include "app_paths.h"

/* (app_paths.c says its decision in the start report: not this test's) */
void app_report(const char *unit, const char *decided, const char *why_fmt, ...) { (void)unit, (void)decided, (void)why_fmt; }

static int s_bad, s_run;
#define CHECK(c, ...) do { s_run++; if (!(c)) { s_bad++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void mk(const char *p)
{
    if (app_paths_make_dirs(p) != 0) {
        printf("cannot make %s\n", p);
        exit(2);
    }
}
static void put_env(const char *name, const char *value)
{
#if defined(_WIN32)
    SetEnvironmentVariableA(name, value);
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}
/* Modes chosen at `modes` ("" none); 1 when the player's files are kept in `folder` */
static int kept(const char *modes, const char *folder, char *why, size_t n)
{
    app_paths_chosen c;
    memset(&c, 0, sizeof c);
    snprintf(c.kind[APP_PATH_MODES], sizeof c.kind[APP_PATH_MODES], "%s", modes);
    app_paths_choose(&c);
    why[0] = 0;
    return app_paths_kept_in(folder, why, n);
}
static void upper(char *s)
{
    for (; *s; s++)
        *s = (char)toupper((unsigned char)*s);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        printf("paths_inside_test DIR (a new folder)\n");
        return 2;
    }
    char d[1040], p[1100], q[1100], cur[1100], why[1400];
    struct stat st;
    if (stat(argv[1], &st) == 0 || app_path_absolute(argv[1], d, sizeof d) != 0) {
        printf("%s: not a new folder\n", argv[1]);
        return 2;
    }
    /* the installed layout on a test's roots: DIR/Documents, DIR/Local; Velopack's copy at DIR/Local/Piconet.Test */
    snprintf(p, sizeof p, "%s" SEP "Documents", d), mk(p), put_env("PICONET_DOCUMENTS", p);
    snprintf(p, sizeof p, "%s" SEP "Local", d), mk(p), put_env("PICONET_LOCALAPPDATA", p);
    snprintf(cur, sizeof cur, "%s" SEP "Local" SEP "Piconet" SEP "current", d), mk(cur);
    snprintf(p, sizeof p, "%s" SEP "Local" SEP "Piconet" SEP "current2", d), mk(p);
    snprintf(p, sizeof p, "%s" SEP "Local" SEP "Piconet-old", d), mk(p);
    app_paths_init(NULL, 1);
    CHECK(app_paths_layout() == APP_LAYOUT_INSTALLED, "the layout is %s", app_paths_layout_name());

    /* 1. nothing chosen: the player's folders are Documents' and Local\Piconet's own, never `current` */
    CHECK(!kept("", cur, why, sizeof why), "nothing chosen: %s", why);
    /* ... asked of the settings' own folder (Windows: Local\Piconet, which holds `current` here): Settings */
    CHECK(kept("", app_path(APP_PATH_PROGRAM), why, sizeof why) && strstr(why, "Settings"), "the settings' own folder: %s", why);
    /* 2. Modes chosen inside `current`, and exactly `current` */
    snprintf(p, sizeof p, "%s" SEP "Modes", cur);
    CHECK(kept(p, cur, why, sizeof why) && strstr(why, "Modes"), "Modes inside current: %s", why);
    CHECK(kept(cur, cur, why, sizeof why), "Modes = current itself");
    /* 3. outside: Documents, the siblings whose names start with the folder's */
    snprintf(p, sizeof p, "%s" SEP "Documents" SEP "MyModes", d);
    CHECK(!kept(p, cur, why, sizeof why), "Modes in Documents: %s", why);
    snprintf(p, sizeof p, "%s" SEP "Local" SEP "Piconet" SEP "current2" SEP "Modes", d);
    CHECK(!kept(p, cur, why, sizeof why), "Modes in current2: %s", why);
    snprintf(p, sizeof p, "%s" SEP "Local" SEP "Piconet-old" SEP "Modes", d);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet", d);
    kept(p, q, why, sizeof why);
    CHECK(!strstr(why, "Modes"), "Modes in Piconet-old, asked of Piconet beside it: %s", why);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet" SEP "current" SEP "Modes", d);
    CHECK(!kept(q, p, why, sizeof why), "Modes in current, asked of Piconet-old: %s", why);
    /* 4. the folder asked in other forms: a trailing separator, and (Windows) another case and the other slash */
    snprintf(p, sizeof p, "%s" SEP "Modes", cur);
    snprintf(q, sizeof q, "%s" SEP, cur);
    CHECK(kept(p, q, why, sizeof why), "current with a trailing separator");
#if defined(_WIN32)
    snprintf(q, sizeof q, "%s", cur), upper(q);
    CHECK(kept(p, q, why, sizeof why), "current in capitals: %s", q);
    snprintf(q, sizeof q, "%s", cur);
    for (char *c = q; *c; c++)
        if (*c == '\\')
            *c = '/';
    CHECK(kept(p, q, why, sizeof why), "current with forward slashes: %s", q);
    for (char *c = p; *c; c++)
        if (*c == '\\')
            *c = '/';
    CHECK(kept(p, cur, why, sizeof why), "Modes with forward slashes");
#else
    snprintf(q, sizeof q, "%s", cur), upper(q);
    CHECK(!kept(p, q, why, sizeof why), "Linux: another case is another folder: %s", q);
#endif
    /* 5. Windows' short 8.3 name of a folder inside current (when the volume makes them) */
#if defined(_WIN32)
    {
        snprintf(p, sizeof p, "%s" SEP "Long folder name of modes", cur), mk(p);
        char s[1100];
        const DWORD k = GetShortPathNameA(p, s, sizeof s);
        if (k > 0 && k < sizeof s && strcmp(s, p) != 0 && !strstr(s, "Long folder name")) {
            CHECK(kept(s, cur, why, sizeof why), "the short name %s", s);
            printf("short name: %s\n", s);
        } else
            printf("short name: none on this volume (not checked)\n");
    }
#endif
    /* 6. a link into current from outside (counted), and one inside current leading out (counted: its text is inside) */
    {
        char link[1100], out_dir[1100], cmd[3000];
        snprintf(link, sizeof link, "%s" SEP "Documents" SEP "linked", d);
        snprintf(out_dir, sizeof out_dir, "%s" SEP "outside", d), mk(out_dir);
        snprintf(q, sizeof q, "%s" SEP "out", cur);
#if defined(_WIN32)
        snprintf(cmd, sizeof cmd, "cmd /c mklink /J \"%s\" \"%s\" >NUL && cmd /c mklink /J \"%s\" \"%s\" >NUL", link, cur, q, out_dir);
#else
        snprintf(cmd, sizeof cmd, "ln -s '%s' '%s' && ln -s '%s' '%s'", cur, link, out_dir, q);
#endif
        if (system(cmd) == 0) {
            snprintf(p, sizeof p, "%s" SEP "Modes", link);
            CHECK(kept(p, cur, why, sizeof why), "Modes through a link into current: %s", p);
            snprintf(p, sizeof p, "%s" SEP "Modes", q);
            CHECK(kept(p, cur, why, sizeof why), "Modes through a link inside current that leads out: %s", p);
            snprintf(p, sizeof p, "%s" SEP "Modes", out_dir);
            CHECK(!kept(p, cur, why, sizeof why), "Modes in the folder outside (the link's target): %s", why);
        } else {
            s_bad++;
            printf("FAIL: the links could not be made: %s\n", cmd);
        }
    }
    printf("%s (%d checks)\n", s_bad ? "paths_inside_test: FAILED" : "paths_inside_test: PASS", s_run);
    return s_bad ? 1 : 0;
}
