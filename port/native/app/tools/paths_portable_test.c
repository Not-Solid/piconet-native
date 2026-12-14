/* paths_portable_test.c: the portable layouts of app_paths.c (app_paths.h APP_LAYOUT_PORTABLE) found from where the
 * program is, on hand-made folders: portable.txt beside the program, Velopack's portable zip (`current` with `.portable`
 * beside it, the 0.6.x launcher's `data` there), an AppImage with its portable home (NAME.AppImage.home, APPIMAGE and
 * APPDIR as the runtime gives them, the XDG folders pointed inside it), and the cases that are none of them.
 * And (modeloss-1) which of them keep the player's files inside the program's own folder (app_paths_kept_in): a
 * portable.txt inside Velopack's `current`, a folder chosen inside `current`, the ones an update must never replace.
 *   cc -I port/native/app port/native/app/tools/paths_portable_test.c port/native/app/app_paths.c -o T && T DIR
 * The test copies itself into DIR's folders and runs each copy (the layout is found from the program's own folder).
 * DIR: a new folder (left there). Linux only. SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "app_paths.h"

/* (app_paths.c says its decision in the start report: not this test's) */
void app_report(const char *unit, const char *decided, const char *why_fmt, ...) { (void)unit, (void)decided, (void)why_fmt; }

/* the child: the layout this copy finds, one line a value; `modes` a folder the player chose for Modes (NULL none);
 * kept= whether a folder of the player's is in the program's own folder (app_paths_kept_in) */
static int report(const char *modes)
{
    app_paths_init(NULL, 0);
    if (modes) {
        app_paths_chosen c;
        app_paths_chosen_get(&c);
        snprintf(c.kind[APP_PATH_MODES], sizeof c.kind[APP_PATH_MODES], "%s", modes);
        app_paths_choose(&c);
    }
    char why[1200] = "";
    const int kept = app_paths_kept_in(app_paths_program_dir(), why, sizeof why);
    printf("layout=%s portable=%d user=%s program=%s cache=%s logs=%s input=%s launcher=%s replays=%s\n",
           app_paths_layout_name(), (int)app_paths_portable(), app_path(APP_PATH_USER), app_path(APP_PATH_PROGRAM),
           app_path(APP_PATH_CACHE), app_path(APP_PATH_LOGS), app_path(APP_PATH_INPUT), app_paths_launcher_data(),
           app_path(APP_PATH_REPLAYS));
    printf("kept=%d %s\n", kept, why);
    const char *v[] = {"HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"};
    for (int i = 0; i < 5; i++)
        printf("%s=%s\n", v[i], getenv(v[i]) ? getenv(v[i]) : "");
    return 0;
}

static int s_bad;
#define CHECK(c, ...) do { if (!(c)) { s_bad++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void sh(const char *cmd)
{
    if (system(cmd) != 0) {
        printf("failed: %s\n", cmd);
        exit(2);
    }
}
/* the copy at PATH run with the environment ENV (a shell prefix), its report into out */
static void run_with(const char *self, const char *path, const char *env, const char *words, char *out, size_t n)
{
    char cmd[4096];
    snprintf(cmd, sizeof cmd, "mkdir -p \"$(dirname '%s')\" && cp '%s' '%s'", path, self, path);
    sh(cmd);
    snprintf(cmd, sizeof cmd, "env -u APPDIR -u APPIMAGE -u PICONET_DOCUMENTS -u PICONET_LOCALAPPDATA %s '%s' --report %s", env, path, words);
    FILE *p = popen(cmd, "r");
    size_t k = p ? fread(out, 1, n - 1, p) : 0;
    out[k] = 0;
    if (p)
        pclose(p);
}
static void run(const char *self, const char *path, const char *env, char *out, size_t n)
{
    run_with(self, path, env, "", out, n);
}
static int has(const char *text, const char *line)
{
    char want[2048];
    snprintf(want, sizeof want, "%s", line);
    return strstr(text, want) != NULL;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--report"))
        return report(argc > 2 ? argv[2] : NULL);
    if (argc < 2) {
        printf("paths_portable_test DIR (a new folder)\n");
        return 2;
    }
    char self[1024], d[1024], p[2048], w[2048], out[8192];
    const ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
    self[k > 0 ? k : 0] = 0;
    if (mkdir(argv[1], 0755) != 0 || !realpath(argv[1], d)) {
        printf("%s: not a new folder\n", argv[1]);
        return 2;
    }

    /* 1. portable.txt beside the program: the program's folder */
    snprintf(p, sizeof p, "%s/txt/T", d);
    snprintf(w, sizeof w, "mkdir -p %s/txt && touch %s/txt/portable.txt", d, d), sh(w);
    run(self, p, "", out, sizeof out);
    snprintf(w, sizeof w, "layout=portable portable=1 user=%s/txt program=%s/txt cache=%s/txt/Cache logs=%s/txt/Logs input=%s/txt/recomp-user launcher= replays=%s/txt/Replays",
             d, d, d, d, d, d);
    CHECK(has(out, w), "portable.txt: %s", out);
    CHECK(has(out, "kept=1 Replays"), "portable.txt: the player's files in the program's folder: %s", out);

    /* 2. Velopack's portable zip: ZIP/current/T, ZIP/.portable: the zip's folder, the launcher's data in ZIP/data */
    snprintf(w, sizeof w, "mkdir -p %s/zip/current && touch %s/zip/.portable", d, d), sh(w);
    snprintf(p, sizeof p, "%s/zip/current/T", d);
    run(self, p, "", out, sizeof out);
    snprintf(w, sizeof w, "layout=portable portable=2 user=%s/zip program=%s/zip cache=%s/zip/Cache logs=%s/zip/Logs input=%s/zip/recomp-user launcher=%s/zip/data replays=%s/zip/Replays",
             d, d, d, d, d, d, d);
    CHECK(has(out, w), "the portable zip: %s", out);
    CHECK(has(out, "kept=0"), "the portable zip: nothing of the player's in `current`: %s", out);
    /* ... the same with a test's profile named: the portable zip still wins (a hidden run of the zip keeps to it) */
    char envp[2048];
    snprintf(envp, sizeof envp, "PICONET_DOCUMENTS=%s/docs PICONET_LOCALAPPDATA=%s/local", d, d);
    run(self, p, envp, out, sizeof out);
    CHECK(has(out, "layout=portable portable=2"), "the portable zip over a test's profile: %s", out);

    /* 3. `current` without .portable (Setup's installed layout): not portable; with a test's profile, installed */
    snprintf(p, sizeof p, "%s/inst/current/T", d);
    run(self, p, envp, out, sizeof out);
    CHECK(has(out, "layout=installed portable=0") && !has(out, "launcher= "), "installed: %s", out);
    snprintf(w, sizeof w, "launcher=%s/local/fzgx-launcher", d);
    CHECK(has(out, w), "installed: the launcher's folder is the profile's: %s", out);
    CHECK(has(out, "kept=0"), "installed: nothing of the player's in `current`: %s", out);
    /* ... Modes chosen inside `current` (Options > Storage names any folder): kept there, what an update replaces */
    snprintf(w, sizeof w, "'%s/inst/current/Modes'", d);
    run_with(self, p, envp, w, out, sizeof out);
    CHECK(has(out, "layout=installed") && has(out, "kept=1 Modes"), "installed, Modes chosen inside current: %s", out);
    snprintf(w, sizeof w, "'%s/elsewhere/Modes'", d);
    run_with(self, p, envp, w, out, sizeof out);
    CHECK(has(out, "kept=0"), "installed, Modes chosen outside current: %s", out);
    /* ... a portable.txt put inside Velopack's `current` (Setup's layout, Update.exe and sq.version there): portable.txt
     * wins, so every file of the player's is in `current`, which each update replaces whole (app_update.c: off) */
    snprintf(w, sizeof w, "mkdir -p %s/vel/current && touch %s/vel/Update.exe %s/vel/current/sq.version %s/vel/current/portable.txt",
             d, d, d, d), sh(w);
    snprintf(p, sizeof p, "%s/vel/current/T", d);
    run(self, p, "", out, sizeof out);
    snprintf(w, sizeof w, "layout=portable portable=1 user=%s/vel/current program=%s/vel/current", d, d);
    CHECK(has(out, w) && has(out, "kept=1 Replays"), "portable.txt inside Velopack's current: %s", out);
    snprintf(p, sizeof p, "%s/inst/current/T", d);   /* (back to the installed copy for what follows) */
    /* ... a .portable beside a folder that is not `current`: nothing */
    snprintf(w, sizeof w, "mkdir -p %s/other/bin && touch %s/other/.portable", d, d), sh(w);
    snprintf(p, sizeof p, "%s/other/bin/T", d);
    run(self, p, "", out, sizeof out);
    CHECK(has(out, "layout=none portable=0"), ".portable beside another folder: %s", out);

    /* 4. an AppImage with its portable home: APPDIR the mount (the program in APPDIR/usr/bin), APPIMAGE the file, the
     * folder NAME.AppImage.home beside it; the XDG folders a desktop exported pointed inside it */
    snprintf(w, sizeof w, "mkdir -p %s/img/P.AppImage.home %s/mnt/usr/bin && touch %s/img/P.AppImage", d, d, d), sh(w);
    snprintf(p, sizeof p, "%s/mnt/usr/bin/T", d);
    snprintf(envp, sizeof envp, "APPDIR=%s/mnt APPIMAGE=%s/img/P.AppImage HOME=%s/img/P.AppImage.home XDG_CACHE_HOME=%s/elsewhere/cache "
             "XDG_DATA_HOME=%s/elsewhere/data XDG_CONFIG_HOME=%s/elsewhere/config XDG_STATE_HOME=%s/img/P.AppImage.home/st", d, d, d, d, d, d, d);
    run(self, p, envp, out, sizeof out);
    snprintf(w, sizeof w, "layout=portable portable=3 user=%s/img/P.AppImage.home program=%s/img/P.AppImage.home cache=%s/img/P.AppImage.home/Cache "
             "logs=%s/img/P.AppImage.home/Logs input=%s/img/P.AppImage.home/recomp-user launcher= replays=%s/img/P.AppImage.home/Replays", d, d, d, d, d, d);
    CHECK(has(out, w), "the AppImage's home: %s", out);
    snprintf(w, sizeof w, "XDG_CACHE_HOME=%s/img/P.AppImage.home/.cache\n", d); CHECK(has(out, w), "XDG_CACHE_HOME: %s", out);
    snprintf(w, sizeof w, "XDG_DATA_HOME=%s/img/P.AppImage.home/.local/share\n", d); CHECK(has(out, w), "XDG_DATA_HOME: %s", out);
    snprintf(w, sizeof w, "XDG_CONFIG_HOME=%s/img/P.AppImage.home/.config\n", d); CHECK(has(out, w), "XDG_CONFIG_HOME: %s", out);
    snprintf(w, sizeof w, "XDG_STATE_HOME=%s/img/P.AppImage.home/st\n", d); CHECK(has(out, w), "XDG_STATE_HOME kept (inside): %s", out);
    /* ... the runtime's NAME.AppImage.config (XDG_CONFIG_HOME) is kept: beside the AppImage too */
    snprintf(w, sizeof w, "mkdir -p %s/img/P.AppImage.config", d), sh(w);
    snprintf(envp, sizeof envp, "APPDIR=%s/mnt APPIMAGE=%s/img/P.AppImage XDG_CONFIG_HOME=%s/img/P.AppImage.config", d, d, d);
    run(self, p, envp, out, sizeof out);
    snprintf(w, sizeof w, "XDG_CONFIG_HOME=%s/img/P.AppImage.config\n", d); CHECK(has(out, w), "the runtime's .config kept: %s", out);
    /* ... no .home: not portable (an AppImage of the installed kind: its start is a player's or a test's) */
    snprintf(w, sizeof w, "mkdir -p %s/img2 && touch %s/img2/Q.AppImage", d, d), sh(w);
    snprintf(envp, sizeof envp, "APPDIR=%s/mnt APPIMAGE=%s/img2/Q.AppImage XDG_CACHE_HOME=%s/elsewhere/cache", d, d, d);
    run(self, p, envp, out, sizeof out);
    snprintf(w, sizeof w, "XDG_CACHE_HOME=%s/elsewhere/cache\n", d);
    CHECK(has(out, "layout=none portable=0") && has(out, w), "an AppImage without its home: %s", out);
    /* ... an APPIMAGE inherited by a program outside APPDIR: not this program's AppImage */
    snprintf(p, sizeof p, "%s/outside/T", d);
    snprintf(envp, sizeof envp, "APPDIR=%s/mnt APPIMAGE=%s/img/P.AppImage", d, d);
    run(self, p, envp, out, sizeof out);
    CHECK(has(out, "layout=none portable=0"), "APPIMAGE inherited outside APPDIR: %s", out);
    printf("%s\n", s_bad ? "paths_portable_test: FAILED" : "paths_portable_test: PASS (portable.txt, the portable zip, the AppImage's home, the cases that are none, and the player's files kept inside the program's folder)");
    return s_bad ? 1 : 0;
}
