/* paths_move_test.c: Options > Storage's move (app_paths_move.c) never removes the only copy of a player's file. On
 * hand-made folders under DIR (the installed layout on a test's roots), Windows and Linux alike:
 *   a plain move (copied, then the old removed);
 *   the new folder another name for the old one (a symbolic link; Windows a junction, and with a drive letter given a
 *     `subst` drive, removed again at the end), for a folder inside the old one, and for the folder around it: refused,
 *     nothing copied or removed;
 *   a new folder whose subfolder leads back into the old one (no folder question can see it): the file identity check
 *     stops it, nothing removed;
 *   a new folder inside the program's own folder (the test's folder, an installed copy's `current`), and inside an
 *     installed copy's Velopack root (a copy of the test run in DIR/Local/Piconet.Test/current with Update beside it):
 *     refused; the settings' own folder beside that root: allowed.
 * Before modeloss-1 the link cases removed the file ("Moved 1 file.", the file gone at both names).
 *   Linux:   cc -I port/native/app port/native/app/tools/paths_move_test.c port/native/app/app_paths_move.c
 *            port/native/app/app_paths.c -o T && T DIR
 *   Windows: as tools/paths_inside_test.c (clang + lld-link with app_paths_move.c too), then T.exe DIR [X:] (X: a free
 *            drive letter for the subst case; none: not checked)
 * DIR: a new folder (left there). SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#define SEP "\\"
#define EXE ".exe"
#else
#include <unistd.h>
#define SEP "/"
#define EXE ""
#endif

#include "app_paths.h"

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
static int there(const char *p)
{
    struct stat s;
    return stat(p, &s) == 0;
}
static void put(const char *p, const char *text)
{
    FILE *f = fopen(p, "wb");
    if (!f || fputs(text, f) < 0 || fclose(f) != 0) {
        printf("cannot write %s\n", p);
        exit(2);
    }
}
/* a link at `link` to the folder `to`: Windows a junction (no rights needed), else a symbolic link */
static int link_to(const char *to, const char *link)
{
    char cmd[3000];
#if defined(_WIN32)
    snprintf(cmd, sizeof cmd, "cmd /c mklink /J \"%s\" \"%s\" >NUL", link, to);
#else
    snprintf(cmd, sizeof cmd, "ln -s '%s' '%s'", to, link);
#endif
    return system(cmd);
}
/* one move of from to to; its line into line */
static int move(const char *from, const char *to, char *line, size_t n)
{
    const char *f[1] = {from}, *t[1] = {to};
    app_move_state st;
    const int r = app_move_now(f, t, 1, &st);
    snprintf(line, n, "%s (copied %d, same %d, removed %d)", st.line, st.copied, st.same, st.removed);
    return r;
}
/* a folder with a player's file in it: DIR/name/race.fzrp; its file's path into file */
static void folder_with_file(const char *d, const char *name, char *dir, char *file, size_t n)
{
    snprintf(dir, n, "%s" SEP "%s", d, name), mk(dir);
    snprintf(file, n, "%s" SEP "race.fzrp", dir);
    put(file, "a player's replay");
}

/* the child: run as DIR/Local/Piconet.Test/current/T with DIR/Local/Piconet.Test/Update beside `current` */
static int child(const char *d)
{
    char p[1100], q[1100], f[1100], line[400];
    snprintf(p, sizeof p, "%s" SEP "Documents", d), put_env("PICONET_DOCUMENTS", p);
    snprintf(p, sizeof p, "%s" SEP "Local", d), put_env("PICONET_LOCALAPPDATA", p);
    app_paths_init(NULL, 1);
    CHECK(app_paths_layout() == APP_LAYOUT_INSTALLED, "child: the layout is %s", app_paths_layout_name());
    folder_with_file(d, "Documents" SEP "Piconet" SEP "Ghosts", p, f, sizeof p);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet.Test" SEP "Kept", d);
    CHECK(move(p, q, line, sizeof line) != 0 && there(f) && !there(q), "child: into the Velopack root beside current: %s", line);
    CHECK(strstr(line, "Uninstalling removes everything in ") == line && strstr(line, "Piconet.Test. Choose a folder outside it."),
          "child: the install root's words: %s", line);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet.Test" SEP "current" SEP "Kept", d);
    CHECK(move(p, q, line, sizeof line) != 0 && there(f) && !there(q), "child: into current: %s", line);
    CHECK(strstr(line, "Uninstalling removes everything in ") == line && strstr(line, "Piconet.Test. Choose a folder outside it."),
          "child: current's words (the install root named): %s", line);
    printf("child: refused: %s\n", line);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet" SEP "Ghosts", d);   /* (the settings' folder: no uninstall takes it) */
    CHECK(move(p, q, line, sizeof line) == 0, "child: into the settings' folder beside the root: %s", line);
    snprintf(p, sizeof p, "%s" SEP "race.fzrp", q);
    CHECK(there(p) && !there(f), "child: the file moved to %s", p);
    printf("child: %d checks, %d failed\n", s_run, s_bad);
    return s_bad ? 1 : 0;
}

static int copy_self(const char *to)
{
    char self[1100];
#if defined(_WIN32)
    const DWORD k = GetModuleFileNameA(NULL, self, sizeof self);
    if (k == 0 || k >= sizeof self)
        return -1;
    return CopyFileA(self, to, TRUE) ? 0 : -1;
#else
    const ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
    if (k <= 0)
        return -1;
    self[k] = 0;
    FILE *a = fopen(self, "rb"), *b = a ? fopen(to, "wb") : NULL;
    int ok = a && b;
    char buf[1 << 16];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0)
        ok = fwrite(buf, 1, n, b) == n;
    if (a)
        fclose(a);
    if (b)
        ok = fclose(b) == 0 && ok;
    return ok ? chmod(to, 0755) : -1;
#endif
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "child"))
        return child(argv[2]);
    if (argc < 2) {
        printf("paths_move_test DIR (a new folder) [X: a free drive letter for subst, Windows]\n");
        return 2;
    }
    char d[1040], p[1100], q[1100], f[1100], g[1100], line[400];
    struct stat st;
    if (stat(argv[1], &st) == 0 || app_path_absolute(argv[1], d, sizeof d) != 0) {
        printf("%s: not a new folder\n", argv[1]);
        return 2;
    }
    snprintf(p, sizeof p, "%s" SEP "Documents", d), mk(p), put_env("PICONET_DOCUMENTS", p);
    snprintf(p, sizeof p, "%s" SEP "Local", d), mk(p), put_env("PICONET_LOCALAPPDATA", p);
    app_paths_init(NULL, 1);
    CHECK(app_paths_layout() == APP_LAYOUT_INSTALLED, "the layout is %s", app_paths_layout_name());

    /* 1. a plain move: copied, then the old removed */
    folder_with_file(d, "A", p, f, sizeof p);
    snprintf(q, sizeof q, "%s" SEP "B", d);
    snprintf(g, sizeof g, "%s" SEP "race.fzrp", q);
    CHECK(move(p, q, line, sizeof line) == 0 && there(g) && !there(f), "a plain move: %s", line);

    /* 2. the new folder a link to the old one: refused, the file where it was */
    folder_with_file(d, "S2", p, f, sizeof p);
    snprintf(q, sizeof q, "%s" SEP "L2", d);
    CHECK(link_to(p, q) == 0, "the link %s", q);
    CHECK(move(p, q, line, sizeof line) != 0 && there(f), "the new folder a link to the old: %s", line);
    printf("refused (a link to the old folder): %s\n", line);

    /* 3. a link to a folder inside the old one, 4. a link to the folder around it */
    folder_with_file(d, "S3", p, f, sizeof p);
    snprintf(g, sizeof g, "%s" SEP "inner", p), mk(g);
    snprintf(q, sizeof q, "%s" SEP "L3", d);
    CHECK(link_to(g, q) == 0, "the link %s", q);
    CHECK(move(p, q, line, sizeof line) != 0 && there(f), "the new folder a link inside the old: %s", line);
    snprintf(g, sizeof g, "%s" SEP "Around", d), mk(g);
    folder_with_file(g, "S4", p, f, sizeof p);
    snprintf(q, sizeof q, "%s" SEP "L4", d);
    CHECK(link_to(g, q) == 0, "the link %s", q);
    snprintf(q, sizeof q, "%s" SEP "L4" SEP "S4" SEP "deeper", d);   /* (the old folder's own place, under the link) */
    CHECK(move(p, q, line, sizeof line) != 0 && there(f), "the new folder inside the old through a link around it: %s", line);
    snprintf(q, sizeof q, "%s" SEP "L4", d);
    CHECK(move(p, q, line, sizeof line) != 0 && there(f), "the new folder a link to the folder around the old: %s", line);

    /* 5. the new folder's subfolder leads back into the old one: the file identity stops it */
    folder_with_file(d, "S5", p, f, sizeof p);
    snprintf(g, sizeof g, "%s" SEP "sub", p), mk(g);
    char h[1100];
    snprintf(h, sizeof h, "%s" SEP "deep.fzrp", g);
    put(h, "a ghost");
    snprintf(q, sizeof q, "%s" SEP "T5", d), mk(q);
    char l5[1100];
    snprintf(l5, sizeof l5, "%s" SEP "sub", q);
    CHECK(link_to(g, l5) == 0, "the link %s", l5);
    CHECK(move(p, q, line, sizeof line) != 0 && there(h), "a subfolder of the new leads into the old: %s", line);
    CHECK(strstr(line, "deep.fzrp is already in the new folder. Nothing was removed.") != NULL, "the same file's words: %s", line);
    printf("stopped (a subfolder leads back): %s\n", line);

    /* 6. the new folder inside the program's own folder (this test's): refused, nothing made there */
    folder_with_file(d, "S6", p, f, sizeof p);
    snprintf(q, sizeof q, "%s" SEP "modeloss-move-test-never-made", app_paths_program_dir());
    CHECK(move(p, q, line, sizeof line) != 0 && there(f) && !there(q), "into the program's folder: %s", line);
    CHECK(strstr(line, "Uninstalling removes everything in ") == line && strstr(line, "Choose a folder outside it."),
          "the program's folder's words: %s", line);
    printf("refused (the program's folder): %s\n", line);

#if defined(_WIN32)
    /* 7. Windows: a subst drive for the old folder */
    if (argc >= 3 && strlen(argv[2]) == 2 && argv[2][1] == ':') {
        char cmd[1300];
        folder_with_file(d, "S7", p, f, sizeof p);
        snprintf(cmd, sizeof cmd, "subst %s \"%s\"", argv[2], p);
        if (system(cmd) == 0) {
            snprintf(q, sizeof q, "%s\\", argv[2]);
            CHECK(move(p, q, line, sizeof line) != 0 && there(f), "the new folder a subst drive of the old: %s", line);
            printf("refused (subst %s): %s\n", argv[2], line);
            snprintf(cmd, sizeof cmd, "subst %s /D", argv[2]);
            CHECK(system(cmd) == 0, "subst %s /D", argv[2]);
        } else
            CHECK(0, "subst %s could not be made", argv[2]);
    } else
        printf("subst: no drive letter given (not checked)\n");
    /* 8. Windows: the old folder by its short 8.3 name (when the volume makes them) */
    {
        folder_with_file(d, "Long folder name of ghosts", p, f, sizeof p);
        char s[1100];
        const DWORD k = GetShortPathNameA(p, s, sizeof s);
        if (k > 0 && k < sizeof s && strcmp(s, p) != 0 && !strstr(s, "Long folder name")) {
            CHECK(move(p, s, line, sizeof line) != 0 && there(f), "the new folder the old's short name: %s", line);
            printf("short name: refused: %s\n", line);
        } else
            printf("short name: none on this volume (not checked)\n");
    }
#endif

    /* 9. an installed copy's Velopack root: this test copied into DIR/Local/Piconet.Test/current, Update beside it */
    snprintf(p, sizeof p, "%s" SEP "Local" SEP "Piconet.Test" SEP "current", d), mk(p);
    snprintf(q, sizeof q, "%s" SEP "Local" SEP "Piconet.Test" SEP "Update" EXE, d), put(q, "");
    snprintf(q, sizeof q, "%s" SEP "paths_move_test" EXE, p);
    CHECK(copy_self(q) == 0, "the copy %s", q);
    char cmd[2400];
#if defined(_WIN32)
    snprintf(cmd, sizeof cmd, "\"\"%s\" child \"%s\"\"", q, d);
#else
    snprintf(cmd, sizeof cmd, "'%s' child '%s'", q, d);
#endif
    fflush(stdout);
    CHECK(system(cmd) == 0, "the installed copy's checks (above)");

    printf("%s (%d checks)\n", s_bad ? "paths_move_test: FAILED" : "paths_move_test: PASS", s_run);
    return s_bad ? 1 : 0;
}
