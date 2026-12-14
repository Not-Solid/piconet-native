/* app_paths.c: where the player's files are kept (app_paths.h; README.md "Where files are kept").
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "app_paths.h"
#include "app_report.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(_WIN32)
#include <windows.h>
#include <shlobj.h>
#include <direct.h>
#define SEP '\\'
#else
#include <unistd.h>
#define SEP '/'
#endif

#define PATH_MAX_ 1040
static const char *const s_names[APP_PATH_KINDS] = {
    "Replays", "Ghosts", "Emblems", "Machines", "Modes", "Mods", "Courses", "Screenshots", "Import", "Saves", "Balance",
    "Textures", "Presets", "Your files", "Settings", "Controllers", "Caches", "Graphics cache", "Logs", "Disc",
};
/* the launcher's data folder's own names (APP_LAYOUT_DATA): the kinds it had, as it had them */
static const char *const s_data_names[APP_PATH_USER_KINDS] = {
    "replays", "Ghosts", "emblem", "Machines", "Modes", "Mods", "Courses", "Screenshots", "Import", "progression", "Balance",
    "Textures", "Presets",
};

static struct {
    app_layout layout;
    char exe[PATH_MAX_];                    /* the program's folder */
    char user_default[PATH_MAX_];           /* the user files' root without a choice */
    char program[PATH_MAX_], cache_default[PATH_MAX_], logs[PATH_MAX_], input[PATH_MAX_];
    char aurora_given[PATH_MAX_];
    char launcher[PATH_MAX_];               /* the 0.6.x launcher's data folder (installed, Velopack's portable zip) */
    app_portable portable;                  /* which portable copy (APP_LAYOUT_PORTABLE) */
    app_paths_chosen chosen;
    char now[APP_PATH_KINDS][PATH_MAX_];    /* each kind's folder as it stands */
    char deflt[APP_PATH_KINDS][PATH_MAX_];  /* ... and without the player's choice for it */
} P;

/* ---- text ---- */
static void plain(char *p)
{
    for (char *c = p; *c; c++)
        if (*c == '/' || *c == '\\')
            *c = SEP;
    size_t n = strlen(p);
#if defined(_WIN32)
    while (n > 3 && p[n - 1] == SEP)   /* (C:\ keeps its separator) */
#else
    while (n > 1 && p[n - 1] == SEP)
#endif
        p[--n] = 0;
}
static void join(char *out, size_t n, const char *a, const char *b)
{
    const size_t k = strlen(a);
    snprintf(out, n, "%s%s%s", a, k && (a[k - 1] == '/' || a[k - 1] == '\\') ? "" : (char[2]){SEP, 0}, b);
}

int app_path_absolute(const char *path, char *out, size_t n)
{
    if (!path || !*path)
        return -1;
#if defined(_WIN32)
    char full[PATH_MAX_];
    const DWORD k = GetFullPathNameA(path, sizeof full, full, NULL);
    if (k == 0 || k >= sizeof full)
        return -1;
    snprintf(out, n, "%s", full);
#else
    if (path[0] == '/')
        snprintf(out, n, "%s", path);
    else {
        char cwd[PATH_MAX_];
        if (!getcwd(cwd, sizeof cwd))
            return -1;
        snprintf(out, n, "%s/%s", cwd, path);
    }
#endif
    plain(out);
    return 0;
}

int app_path_from_utf8(const char *utf8, char *out, size_t n)
{
#if defined(_WIN32)
    wchar_t w[PATH_MAX_];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, w, PATH_MAX_))
        return -1;
    BOOL lost = FALSE;
    if (!WideCharToMultiByte(CP_ACP, 0, w, -1, out, (int)n, NULL, &lost) || lost)
        return -1;
#else
    snprintf(out, n, "%s", utf8);
#endif
    return 0;
}

int app_path_to_utf8(const char *path, char *out, size_t n)
{
#if defined(_WIN32)
    wchar_t w[PATH_MAX_];
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, w, PATH_MAX_) || !WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL))
        return -1;
#else
    if (snprintf(out, n, "%s", path) >= (int)n)
        return -1;
#endif
    return 0;
}

static int same_text(const char *a, const char *b)
{
    for (;; a++, b++) {
        const int x = *a == '\\' ? '/' : *a, y = *b == '\\' ? '/' : *b;
#if defined(_WIN32)
        if (tolower((unsigned char)x) != tolower((unsigned char)y))
#else
        if (x != y)
#endif
            return 0;
        if (!x)
            return 1;
    }
}
int app_path_same(const char *a, const char *b)
{
    char x[PATH_MAX_], y[PATH_MAX_];
    if (app_path_absolute(a, x, sizeof x) != 0 || app_path_absolute(b, y, sizeof y) != 0)
        return 0;
    return same_text(x, y);
}
int app_path_inside(const char *inner, const char *outer)
{
    char x[PATH_MAX_], y[PATH_MAX_];
    if (app_path_absolute(inner, x, sizeof x) != 0 || app_path_absolute(outer, y, sizeof y) != 0)
        return 0;
    const size_t k = strlen(y);
    if (strlen(x) < k)
        return 0;
    const char keep = x[k];
    x[k] = 0;
    const int head = same_text(x, y);
    x[k] = keep;
    return head && (keep == 0 || keep == '/' || keep == '\\' || (k && (y[k - 1] == '/' || y[k - 1] == '\\')));
}

static int make_one(const char *p)
{
#if defined(_WIN32)
    if (CreateDirectoryA(p, NULL))
        return 0;
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) ? 0 : -1;
#else
    if (mkdir(p, 0777) == 0)
        return 0;
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode) ? 0 : -1;
#endif
}
int app_paths_make_dirs(const char *dir)
{
    char p[PATH_MAX_];
    if (!dir || !*dir || app_path_absolute(dir, p, sizeof p) != 0)
        return -1;
    for (char *c = p + 1; *c; c++)
        if (*c == SEP && c[-1] != ':') {
            *c = 0;
            make_one(p);   /* (a parent that exists already, or a drive's root) */
            *c = SEP;
        }
    return make_one(p);
}

/* (app_paths_move.c's rename_over, moved here for every writer: modeloss-1) */
int app_file_replace(const char *finished, const char *path)
{
#if defined(_WIN32)
    const int ok = MoveFileExA(finished, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    const int ok = rename(finished, path) == 0;
#endif
    if (!ok)
        remove(finished);
    return ok ? 0 : -1;
}

/* ---- the system's folders ---- */
const char *app_paths_program_dir(void)
{
    if (!P.exe[0]) {
#if defined(_WIN32)
        char p[PATH_MAX_];
        const DWORD n = GetModuleFileNameA(NULL, p, sizeof p);
        if (n > 0 && n < sizeof p) {
            char *s = strrchr(p, '\\');
            if (s)
                *s = 0;
            snprintf(P.exe, sizeof P.exe, "%s", p);
        }
#else
        char p[PATH_MAX_];
        const ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
        if (n > 0) {
            p[n] = 0;
            char *s = strrchr(p, '/');
            if (s)
                *s = 0;
            snprintf(P.exe, sizeof P.exe, "%s", p);
        }
#endif
        if (!P.exe[0])
            snprintf(P.exe, sizeof P.exe, ".");
        plain(P.exe);
    }
    return P.exe;
}

static const char *env(const char *name)
{
    const char *v = getenv(name);
    return v && *v ? v : NULL;
}
#if defined(_WIN32)
static int known(int csidl, char *out, size_t n)
{
    char p[MAX_PATH];
    if (SHGetFolderPathA(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, p) != S_OK)
        return -1;
    snprintf(out, n, "%s", p);
    return 0;
}
#else
/* XDG_DOCUMENTS_DIR from ~/.config/user-dirs.dirs ("$HOME/Documents" form), else ~/Documents */
static void documents(const char *home, const char *config, char *out, size_t n)
{
    snprintf(out, n, "%s/Documents", home);
    char path[PATH_MAX_];
    snprintf(path, sizeof path, "%s/user-dirs.dirs", config);
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    char line[PATH_MAX_];
    while (fgets(line, sizeof line, f)) {
        char *v = strstr(line, "XDG_DOCUMENTS_DIR=\"");
        if (v != line)
            continue;
        v += strlen("XDG_DOCUMENTS_DIR=\"");
        char *end = strchr(v, '"');
        if (!end)
            break;
        *end = 0;
        if (!strncmp(v, "$HOME", 5))
            snprintf(out, n, "%s%s", home, v + 5);
        else if (v[0] == '/')
            snprintf(out, n, "%s", v);
        break;
    }
    fclose(f);
}
#endif

static int file_here(const char *p)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
#endif
}
static int folder_here(const char *p)
{
#if defined(_WIN32)
    const DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}
static int same_name(const char *a, const char *b)
{
#if defined(_WIN32)
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return 0;
    return *a == *b;
#else
    return !strcmp(a, b);
#endif
}

/* The portable copies (app_paths.h APP_LAYOUT_PORTABLE): the copy's own folder into root, its kind into P.portable;
 * Velopack's portable zip also names the 0.6.x launcher's data folder in it (P.launcher). 0: none of them */
static int portable_here(char *root, size_t n)
{
    const char *exe = app_paths_program_dir();
    char p[PATH_MAX_];
    join(p, sizeof p, exe, "portable.txt");
    if (file_here(p)) {
        snprintf(root, n, "%s", exe);
        P.portable = APP_PORTABLE_TXT;
        return 1;
    }
    /* Velopack's portable zip: the program in `current`, Velopack's `.portable` beside it (its locator's own test);
     * everything kept beside `current`, never in it (every update replaces `current` whole) */
    const char *base = strrchr(exe, SEP);
    if (base && same_name(base + 1, "current") && base > exe) {
        char top[PATH_MAX_];
        snprintf(top, sizeof top, "%.*s", (int)(base - exe), exe);
        if (!top[0] || (top[1] == ':' && !top[2]))
            snprintf(top + strlen(top), sizeof top - strlen(top), "%c", SEP);   /* (a drive's root, or /) */
        join(p, sizeof p, top, ".portable");
        if (file_here(p)) {
            snprintf(root, n, "%s", top);
            P.portable = APP_PORTABLE_ZIP;
            join(P.launcher, PATH_MAX_, top, "data");   /* (the 0.6.x launcher's: Install.cs DataName) */
            return 1;
        }
    }
#if !defined(_WIN32)
    /* an AppImage with the runtime's portable home beside it: NAME.AppImage.home (the type2 runtime sets HOME to it;
     * --appimage-portable-home makes it). Only for the AppImage running this program: APPIMAGE the file, the program
     * inside APPDIR (the runtime's mount), never an APPIMAGE inherited by another program */
    const char *image = env("APPIMAGE"), *appdir = env("APPDIR");
    if (image && image[0] == '/' && appdir && file_here(image) && !strncmp(exe, appdir, strlen(appdir)) &&
        (exe[strlen(appdir)] == '/' || exe[strlen(appdir)] == 0)) {
        snprintf(p, sizeof p, "%s.home", image);
        if (folder_here(p)) {
            snprintf(root, n, "%s", p);
            P.portable = APP_PORTABLE_APPIMAGE;
            return 1;
        }
    }
#endif
    return 0;
}
#if !defined(_WIN32)
/* An AppImage's portable home: the XDG folders other libraries write (Mesa's and fontconfig's caches, a dialog's
 * recent files) put inside it as well, so that a desktop exporting them does not send those files out of it. A
 * config folder the runtime named (NAME.AppImage.config, XDG_CONFIG_HOME) is beside the AppImage too: kept */
static void appimage_home_env(const char *home)
{
    static const char *const vars[][2] = {{"XDG_CONFIG_HOME", ".config"}, {"XDG_CACHE_HOME", ".cache"},
                                          {"XDG_DATA_HOME", ".local/share"}, {"XDG_STATE_HOME", ".local/state"}};
    char config[PATH_MAX_];
    snprintf(config, sizeof config, "%s", env("APPIMAGE"));
    const size_t k = strlen(config);
    if (k > 5 && !strcmp(config + k - 5, ".home"))
        config[k - 5] = 0;
    snprintf(config + strlen(config), sizeof config - strlen(config), ".config");
    for (int i = 0; i < 4; i++) {
        const char *now = env(vars[i][0]);
        if (now && (app_path_inside(now, home) || (i == 0 && app_path_same(now, config))))
            continue;
        char p[PATH_MAX_];
        join(p, sizeof p, home, vars[i][1]);
        setenv(vars[i][0], p, 1);
    }
}
#endif

/* each kind's folder from the roots and the choices */
static void resolve(void)
{
    memset(P.now, 0, sizeof P.now);
    memset(P.deflt, 0, sizeof P.deflt);
    if (P.layout == APP_LAYOUT_NONE)
        return;
    char user[PATH_MAX_];
    const int user_chosen = P.chosen.user[0] && app_path_absolute(P.chosen.user, user, sizeof user) == 0;
    if (!user_chosen)
        snprintf(user, sizeof user, "%s", P.user_default);
    snprintf(P.now[APP_PATH_USER], PATH_MAX_, "%s", user);
    snprintf(P.deflt[APP_PATH_USER], PATH_MAX_, "%s", P.user_default);
    /* a data folder's own kinds keep its names while the root is the data folder; a chosen root has the new names */
    const int data_names = P.layout == APP_LAYOUT_DATA && !user_chosen;
    for (int k = 0; k < APP_PATH_USER_KINDS; k++) {
        join(P.deflt[k], PATH_MAX_, user, data_names ? s_data_names[k] : s_names[k]);
        if (!P.chosen.kind[k][0] || app_path_absolute(P.chosen.kind[k], P.now[k], PATH_MAX_) != 0)
            snprintf(P.now[k], PATH_MAX_, "%s", P.deflt[k]);
    }
    snprintf(P.now[APP_PATH_PROGRAM], PATH_MAX_, "%s", P.program);
    snprintf(P.now[APP_PATH_INPUT], PATH_MAX_, "%s", P.input);
    snprintf(P.now[APP_PATH_LOGS], PATH_MAX_, "%s", P.logs);
    join(P.now[APP_PATH_DISC], PATH_MAX_, user, s_names[APP_PATH_DISC]);   /* (under the root as chosen: never moved) */
    snprintf(P.deflt[APP_PATH_CACHE], PATH_MAX_, "%s", P.cache_default);
    if (!P.chosen.cache[0] || app_path_absolute(P.chosen.cache, P.now[APP_PATH_CACHE], PATH_MAX_) != 0)
        snprintf(P.now[APP_PATH_CACHE], PATH_MAX_, "%s", P.cache_default);
    join(P.deflt[APP_PATH_AURORA], PATH_MAX_, P.cache_default, "aur");
    if (P.aurora_given[0])
        snprintf(P.now[APP_PATH_AURORA], PATH_MAX_, "%s", P.aurora_given);
    else
        join(P.now[APP_PATH_AURORA], PATH_MAX_, P.now[APP_PATH_CACHE], "aur");
    for (int k = APP_PATH_PROGRAM; k < APP_PATH_KINDS; k++)
        if (!P.deflt[k][0])
            snprintf(P.deflt[k], PATH_MAX_, "%s", P.now[k]);
}

void app_paths_init(const char *data_dir, int player_start)
{
    memset(&P.chosen, 0, sizeof P.chosen);
    P.layout = APP_LAYOUT_NONE;
    P.launcher[0] = 0;
    P.portable = APP_PORTABLE_NOT;
    (void)app_paths_program_dir();   /* (found once, before the layout reads it) */
    char root[PATH_MAX_];
    const char *why = "";   /* (the start report's paths row) */
    if (data_dir && *data_dir && app_path_absolute(data_dir, root, sizeof root) == 0) {
        why = "--data names the folder";
        P.layout = APP_LAYOUT_DATA;
        snprintf(P.user_default, PATH_MAX_, "%s", root);
        snprintf(P.program, PATH_MAX_, "%s", root);
        join(P.cache_default, PATH_MAX_, root, "cache");
        join(P.logs, PATH_MAX_, root, "Logs");
        join(P.input, PATH_MAX_, root, "recomp-user");
    } else if (portable_here(root, sizeof root)) {
        why = P.portable == APP_PORTABLE_ZIP ? "Velopack's portable zip around the program"
              : P.portable == APP_PORTABLE_APPIMAGE ? "an AppImage's portable home" : "portable.txt beside the program";
        P.layout = APP_LAYOUT_PORTABLE;
        snprintf(P.user_default, PATH_MAX_, "%s", root);
        snprintf(P.program, PATH_MAX_, "%s", root);
        join(P.cache_default, PATH_MAX_, root, "Cache");
        join(P.logs, PATH_MAX_, root, "Logs");
        join(P.input, PATH_MAX_, root, "recomp-user");
#if !defined(_WIN32)
        if (P.portable == APP_PORTABLE_APPIMAGE)
            appimage_home_env(root);
#endif
    } else {
        const char *docs = env("PICONET_DOCUMENTS"), *local = env("PICONET_LOCALAPPDATA");
        const int tested = docs && local;   /* a test's throwaway profile, whatever its window */
        why = tested ? "redirected by a test: PICONET_DOCUMENTS and PICONET_LOCALAPPDATA"
              : player_start ? "a player's start: the system's own folders"
                             : "a hidden or headless run with no PICONET_DOCUMENTS and PICONET_LOCALAPPDATA: no player's folder";
        if (!player_start && !tested)
            goto done;
        char d[PATH_MAX_], l[PATH_MAX_];
#if defined(_WIN32)
        if (tested)
            snprintf(d, sizeof d, "%s", docs), snprintf(l, sizeof l, "%s", local);
        else if (known(CSIDL_PERSONAL, d, sizeof d) != 0 || known(CSIDL_LOCAL_APPDATA, l, sizeof l) != 0) {
            why = "a player's start, and Windows named no Documents or LocalAppData folder";
            goto done;
        }
        join(P.user_default, PATH_MAX_, d, "Piconet");
        join(P.program, PATH_MAX_, l, "Piconet");
        join(P.cache_default, PATH_MAX_, P.program, "Cache");
        join(P.logs, PATH_MAX_, P.program, "Logs");
        join(P.input, PATH_MAX_, P.program, "recomp-user");
        join(P.launcher, PATH_MAX_, l, "fzgx-launcher");   /* (the launcher's Branding.DataFolder under LocalApplicationData) */
#else
        const char *home = env("HOME");
        if (!home && !tested) {
            why = "a player's start with no HOME";
            goto done;
        }
        char config[PATH_MAX_], cache[PATH_MAX_], state[PATH_MAX_];
        if (tested) {
            snprintf(d, sizeof d, "%s", docs);
            snprintf(config, sizeof config, "%s/config", local), snprintf(cache, sizeof cache, "%s/cache", local);
            snprintf(state, sizeof state, "%s/state", local);
        } else {
            const char *xc = env("XDG_CONFIG_HOME"), *xk = env("XDG_CACHE_HOME"), *xs = env("XDG_STATE_HOME");
            if (xc) snprintf(config, sizeof config, "%s", xc); else snprintf(config, sizeof config, "%s/.config", home);
            if (xk) snprintf(cache, sizeof cache, "%s", xk); else snprintf(cache, sizeof cache, "%s/.cache", home);
            if (xs) snprintf(state, sizeof state, "%s", xs); else snprintf(state, sizeof state, "%s/.local/state", home);
            documents(home, config, d, sizeof d);
        }
        /* the launcher's: .NET's LocalApplicationData is XDG_DATA_HOME, else ~/.local/share; a test's root its own */
        if (tested)
            join(P.launcher, PATH_MAX_, local, "fzgx-launcher");
        else if (env("XDG_DATA_HOME"))
            join(P.launcher, PATH_MAX_, env("XDG_DATA_HOME"), "fzgx-launcher");
        else
            snprintf(P.launcher, PATH_MAX_, "%s/.local/share/fzgx-launcher", home);
        (void)l;
        join(P.user_default, PATH_MAX_, d, "Piconet");
        join(P.program, PATH_MAX_, config, "piconet");
        join(P.cache_default, PATH_MAX_, cache, "piconet");
        snprintf(P.logs, PATH_MAX_, "%s/piconet/Logs", state);
        join(P.input, PATH_MAX_, P.program, "recomp-user");
#endif
        P.layout = APP_LAYOUT_INSTALLED;
    }
done:
    plain(P.user_default), plain(P.program), plain(P.cache_default), plain(P.logs), plain(P.input), plain(P.launcher);
    resolve();
    if (P.layout == APP_LAYOUT_NONE)
        app_report("paths", "none", "%s", why[0] ? why : "no folder could be found");
    else
        app_report("paths", app_paths_layout_name(), "%s; your files %s, settings %s", why, app_path(APP_PATH_USER),
                   app_path(APP_PATH_PROGRAM));
}

app_layout app_paths_layout(void) { return P.layout; }
const char *app_paths_launcher_data(void)
{
    return P.layout == APP_LAYOUT_INSTALLED || (P.layout == APP_LAYOUT_PORTABLE && P.portable == APP_PORTABLE_ZIP) ? P.launcher : "";
}
app_portable app_paths_portable(void) { return P.layout == APP_LAYOUT_PORTABLE ? P.portable : APP_PORTABLE_NOT; }
const char *app_paths_layout_name(void)
{
    static const char *const n[] = {"none", "installed", "portable", "data folder"};
    return n[P.layout];
}
void app_paths_choose(const app_paths_chosen *c)
{
    P.chosen = *c;
    resolve();
}
void app_paths_chosen_get(app_paths_chosen *out) { *out = P.chosen; }
void app_paths_aurora_given(const char *dir)
{
    if (!dir || !*dir || app_path_absolute(dir, P.aurora_given, sizeof P.aurora_given) != 0)
        P.aurora_given[0] = 0;
    resolve();
}
int app_paths_aurora_is_given(void) { return P.aurora_given[0] != 0; }

const char *app_path(int kind) { return kind >= 0 && kind < APP_PATH_KINDS ? P.now[kind] : ""; }
const char *app_path_default(int kind) { return kind >= 0 && kind < APP_PATH_KINDS ? P.deflt[kind] : ""; }
const char *app_path_name(int kind) { return kind >= 0 && kind < APP_PATH_KINDS ? s_names[kind] : ""; }
int app_path_is_chosen(int kind)
{
    if (kind >= 0 && kind < APP_PATH_USER_KINDS)
        return P.chosen.kind[kind][0] != 0;
    if (kind == APP_PATH_USER)
        return P.chosen.user[0] != 0;
    if (kind == APP_PATH_CACHE)
        return P.chosen.cache[0] != 0;
    return 0;
}
const char *app_path_make(int kind)
{
    const char *p = app_path(kind);
    if (!*p || app_paths_make_dirs(p) != 0)
        return "";
    return p;
}
int app_path_file(int kind, const char *name, int make, char *out, size_t n)
{
    const char *d = make ? app_path_make(kind) : app_path(kind);
    if (!*d)
        return -1;
    join(out, n, d, name);
    plain(out);
    return 0;
}

/* a folder as the system resolves it (links and junctions followed; Windows' short 8.3 names made long, its case the
 * disk's): its nearest existing folder resolved, the rest of the path kept after it. -1: nothing of it exists */
static int resolved(const char *path, char *out, size_t n)
{
    char p[PATH_MAX_];
    if (app_path_absolute(path, p, sizeof p) != 0)
        return -1;
    size_t cut = strlen(p);
    for (;;) {
        const char keep = p[cut];
        p[cut] = 0;
        char r[4096];   /* (realpath's PATH_MAX) */
        int ok = 0;
        if (folder_here(p)) {
#if defined(_WIN32)
            HANDLE h = CreateFileA(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                const DWORD k = GetFinalPathNameByHandleA(h, r, sizeof r, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
                CloseHandle(h);
                if (k > 0 && k < sizeof r) {
                    ok = 1;
                    if (!strncmp(r, "\\\\?\\UNC\\", 8))   /* (\\?\UNC\server\share: \\server\share) */
                        memmove(r + 1, r + 7, strlen(r + 7) + 1);
                    else if (!strncmp(r, "\\\\?\\", 4))
                        memmove(r, r + 4, strlen(r + 4) + 1);
                }
            }
#else
            ok = realpath(p, r) != NULL;
#endif
        }
        p[cut] = keep;
        if (ok) {
            snprintf(out, n, "%s%s", r, p + cut);
            plain(out);
            return 0;
        }
        const size_t was = cut;
        while (cut > 0 && p[cut - 1] != SEP)   /* (one folder up) */
            cut--;
        if (cut <= 1)
            return -1;
        cut--;
#if defined(_WIN32)
        if (cut == 2 && p[1] == ':')
            cut = 3;   /* (C:\ itself) */
#endif
        if (cut >= was)
            return -1;   /* (the drive's root did not resolve) */
    }
}
/* inner is outer or inside it: as text (app_path_inside), or as the system resolves both (a junction, a link or a
 * short name that leads into it). Either one counts: an update must never meet a folder of the player's there */
int app_path_lies_in(const char *inner, const char *outer)
{
    if (app_path_inside(inner, outer))
        return 1;
    char a[PATH_MAX_], b[PATH_MAX_];
    return resolved(inner, a, sizeof a) == 0 && resolved(outer, b, sizeof b) == 0 && app_path_inside(a, b);
}

int app_paths_kept_in(const char *folder, char *why, size_t n)
{
    if (!folder || !*folder)
        return 0;
    for (int k = 0; k < APP_PATH_KINDS; k++) {
        const int players = k < APP_PATH_USER_KINDS || k == APP_PATH_USER || k == APP_PATH_PROGRAM || k == APP_PATH_INPUT ||
                            k == APP_PATH_DISC;
        if (!players || !P.now[k][0] || !app_path_lies_in(P.now[k], folder))
            continue;
        if (why && n)
            snprintf(why, n, "%s (%s)", s_names[k], P.now[k]);
        return 1;
    }
    return 0;
}

/* ---- files kept beside the program before the layout ---- */
static int file_bytes(const char *path, uint8_t **out, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    fseek(f, 0, SEEK_END);
    const long k = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = k >= 0 ? (uint8_t *)malloc((size_t)k + 1) : NULL;
    if (!b || fread(b, 1, (size_t)k, f) != (size_t)k) {
        free(b);
        fclose(f);
        return -1;
    }
    fclose(f);
    *out = b, *n = (size_t)k;
    return 0;
}
static int exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}
void app_paths_adopt(void)
{
    if (P.layout != APP_LAYOUT_DATA)
        return;
    static const char *const files[] = {"garage-builds.json", "garage-emblems.bin"};
    for (int i = 0; i < 2; i++) {
        char old[PATH_MAX_], to[PATH_MAX_], part[PATH_MAX_ + 16];
        join(old, sizeof old, app_paths_program_dir(), files[i]);
        if (app_path_file(APP_PATH_MACHINES, files[i], 0, to, sizeof to) != 0 || exists(to) || !exists(old))
            continue;
        uint8_t *b = NULL, *c = NULL;
        size_t n = 0, m = 0;
        if (file_bytes(old, &b, &n) != 0 || !*app_path_make(APP_PATH_MACHINES)) {
            free(b);
            continue;
        }
        snprintf(part, sizeof part, "%s.copying", to);
        FILE *f = fopen(part, "wb");
        int ok = f && fwrite(b, 1, n, f) == n;
        if (f)
            ok &= fclose(f) == 0;
        ok = ok && file_bytes(part, &c, &m) == 0 && m == n && memcmp(b, c, n) == 0 && rename(part, to) == 0;
        if (!ok)
            remove(part);
        fprintf(stderr, "paths: %s beside the program %s %s (the old one left as it was)\n", files[i],
                ok ? "taken into" : "could not be copied into", to);
        free(b), free(c);
    }
}
